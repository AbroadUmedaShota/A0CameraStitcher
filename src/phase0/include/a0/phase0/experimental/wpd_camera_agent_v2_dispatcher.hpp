#pragma once
// Request dispatcher of the stage 2 Camera Agent (`a0.camera-agent.wpd-dual.v2`). It does for v2 what WpdCameraAgentDispatcher does for v1:
// reads one request with the codec, asks the session, words the answer, and runs the tick and the ending sequence in the same order and under
// the same host lock. The Agent's main serves it (RunWpdCameraAgentNamedPipeServer below); a camera-free host test drives it with the stage 2
// session.
//
// A press is judged by WpdAgentV2JudgePress and by nothing else: the press id ledger, the rule for the reference camera and the session's own
// rule, in that order. The session's rule is the session's Press, which is called only from inside that judgement, once, after the ledger and
// the reference camera; it says whether the press is allowed now and, when it is, takes it in under the same lock, so that nothing can change
// between the answer and the action. A StopLive is judged even when the table of the control presses is full (the ledger's FreshNotRemembered,
// written to the log with a code).
//
// Threads and the ending: as in wpd_camera_agent_dispatcher.hpp (one host lock for the pipe thread and the tick; RequestStop under it, then
// StopAndClose outside it, once).

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_press_judge.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <concepts>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

template <class Value>
using WpdAgentV2Answer = std::variant<Value, WpdAgentV2Rejection>;

// What the dispatcher needs from a stage 2 session. All calls except StopAndClose() are made with the host lock held.
//   RegisteredAliases  as in v1 (the first is the reference camera).
//   StepSizes          the sentences of the two step sizes (hello).
//   State              the state payload. Must not open a camera.
//   Press              called only by the judgement of a press, after the ledger and the reference camera: true when the press is allowed
//                      now, and then it is taken in; false when it is not allowed now, and then nothing changed.
//   Frame              the newest decoded frame of one registered alias.
//   CompositeFrame     the newest picture of the composite.
//   Tick, RequestStop, StopAndClose as in v1.
template <class Session>
concept WpdAgentV2SessionType = requires(
    Session& session, const WpdAgentV2Request& request, const std::string& alias) {
    { session.RegisteredAliases() } -> std::same_as<std::vector<std::string>>;
    { session.StepSizes() } -> std::same_as<std::vector<WpdAgentV2StepSizeText>>;
    { session.State() } -> std::same_as<WpdAgentV2Answer<WpdAgentV2StatePayload>>;
    { session.Press(request) } -> std::same_as<bool>;
    { session.Frame(alias) } -> std::same_as<WpdAgentV2Answer<WpdAgentFramePayload>>;
    { session.CompositeFrame() } -> std::same_as<WpdAgentV2Answer<WpdAgentV2CompositeFramePayload>>;
    { session.Tick() } -> std::same_as<void>;
    { session.RequestStop() } -> std::same_as<void>;
    { session.StopAndClose() } -> std::same_as<void>;
};

template <WpdAgentV2SessionType Session>
class WpdCameraAgentV2Dispatcher final {
public:
    using LogFunction = std::function<void(std::string_view)>;
    using ParentAliveFunction = std::function<bool()>;

    WpdCameraAgentV2Dispatcher(
        Session& session, std::uint32_t parent_process_id, ParentAliveFunction parent_alive, LogFunction log)
        : session_(session), parent_process_id_(parent_process_id),
          parent_alive_(std::move(parent_alive)), log_(std::move(log)) {}

    WpdCameraAgentV2Dispatcher(const WpdCameraAgentV2Dispatcher&) = delete;
    WpdCameraAgentV2Dispatcher& operator=(const WpdCameraAgentV2Dispatcher&) = delete;

    // Never throws and never returns an empty string.
    [[nodiscard]] std::string Handle(std::string_view request) noexcept {
        try {
            std::lock_guard<std::mutex> lock(host_mutex_);
            return HandleLocked(request);
        } catch (...) {
            return FailureAnswer(kWpdAgentRejectedRequestId);
        }
    }

    void OnIdle() noexcept { (void)ObserveParent(); }
    [[nodiscard]] bool ShouldStop() const noexcept { return stop_.load(); }
    [[nodiscard]] bool PeerAllowed(std::uint32_t process_id) const noexcept {
        return parent_process_id_ != 0 && process_id == parent_process_id_;
    }
    void PeerRefused() noexcept {
        const unsigned count = peer_refused_.fetch_add(1) + 1U;
        unsigned power = 1;
        while (power < count && power <= 1'000'000'000U / 10U) power *= 10U;
        if (count == power) Log("agent_peer_refused=" + std::to_string(count));
    }

    void Tick() noexcept {
        if (ObserveParent()) {
            (void)Shutdown();
            return;
        }
        bool faulted = false;
        {
            std::lock_guard<std::mutex> lock(host_mutex_);
            if (closing_) return;
            try {
                session_.Tick();
            } catch (...) {
                faulted = true;
            }
        }
        if (faulted) {
            session_faulted_.store(true);
            Log("agent_session_fault=tick");
            (void)Shutdown();
        }
    }

    // The ending sequence of wpd_camera_agent_dispatcher.hpp: once; RequestStop under the lock, StopAndClose outside it.
    bool Shutdown() noexcept {
        std::lock_guard<std::mutex> once(shutdown_mutex_);
        if (shutdown_done_) return session_closed_;
        stop_.store(true);
        bool closed = true;
        try {
            std::lock_guard<std::mutex> lock(host_mutex_);
            closing_ = true;
            try {
                session_.RequestStop();
            } catch (...) {
                closed = false;
            }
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
    [[nodiscard]] unsigned PeerRefusedCount() const noexcept { return peer_refused_.load(); }

private:
    bool ObserveParent() noexcept {
        if (parent_ended_.load()) return true;
        bool alive = false;
        try {
            alive = parent_alive_ && parent_alive_();
        } catch (...) {
            alive = false;
        }
        if (alive) return false;
        parent_ended_.store(true);
        stop_.store(true);
        return true;
    }

    void Log(const std::string& line) noexcept {
        try {
            if (log_) log_(line);
        } catch (...) {
        }
    }

    [[nodiscard]] static std::string FailureAnswer(std::string_view request_id) noexcept {
        try {
            return BuildWpdAgentV2Rejection(WpdAgentV2Rejection::AgentFailure, request_id);
        } catch (...) {
            return std::string(
                R"({"schemaVersion":"a0.camera-agent.wpd-dual.v2","simulation":false,)"
                R"("marker":"WpdDual","requestId":"rejected","success":false,)"
                R"("resultCode":"AgentFailure","payload":{"detail":)"
                R"("the agent could not handle the request"}})");
        }
    }

    [[nodiscard]] std::string HandleLocked(std::string_view request) {
        if (closing_) {
            const auto parsed = ParseWpdAgentV2Request(request, {});
            return parsed.ok ? FailureAnswer(parsed.request.request_id)
                             : BuildWpdAgentV2Rejection(parsed.rejection, parsed.request_id);
        }
        std::vector<std::string> aliases;
        try {
            aliases = session_.RegisteredAliases();
        } catch (...) {
            return FailureAnswer(kWpdAgentRejectedRequestId);
        }
        const auto parsed = ParseWpdAgentV2Request(request, aliases);
        if (!parsed.ok) return BuildWpdAgentV2Rejection(parsed.rejection, parsed.request_id);
        const WpdAgentV2Request& wanted = parsed.request;
        try {
            return Answer(wanted, aliases);
        } catch (...) {
            return FailureAnswer(wanted.request_id);
        }
    }

    [[nodiscard]] static std::string Reject(WpdAgentV2Rejection rejection, const WpdAgentV2Request& wanted) {
        return BuildWpdAgentV2Rejection(rejection, wanted.request_id);
    }

    [[nodiscard]] std::string AnswerPress(const WpdAgentV2Request& wanted, const std::vector<std::string>& aliases) {
        const WpdAgentV2PressJudgment judgment = WpdAgentV2JudgePress(
            wanted, press_ledger_, aliases, [this, &wanted] { return session_.Press(wanted); });
        if (judgment.ledger_outcome == WpdAgentV2PressLedger::Outcome::FreshNotRemembered) {
            Log("agent_press_ledger=control-full press=StopLive remembered=0");
        }
        if (judgment.rejection) return Reject(*judgment.rejection, wanted);
        WpdAgentV2PressPayload payload;
        payload.press = wanted.press;
        payload.press_id = wanted.press_id;
        payload.camera_alias = wanted.camera_alias;
        payload.direction = wanted.direction;
        payload.size = wanted.size;
        payload.seen_serial = wanted.seen_serial;
        return BuildWpdAgentV2PressResponse(wanted.request_id, payload);
    }

    [[nodiscard]] std::string Answer(const WpdAgentV2Request& wanted, const std::vector<std::string>& aliases) {
        switch (wanted.operation) {
        case WpdAgentV2Operation::Hello:
            return BuildWpdAgentV2HelloResponse(
                wanted.request_id, MakeWpdAgentV2Hello(aliases, session_.StepSizes()));
        case WpdAgentV2Operation::State: {
            auto state = session_.State();
            if (const auto* refusal = std::get_if<WpdAgentV2Rejection>(&state)) return Reject(*refusal, wanted);
            return BuildWpdAgentV2StateResponse(
                wanted.request_id, std::get<WpdAgentV2StatePayload>(state), aliases);
        }
        case WpdAgentV2Operation::Press:
            return AnswerPress(wanted, aliases);
        case WpdAgentV2Operation::Frame: {
            auto frame = session_.Frame(wanted.camera_alias);
            if (const auto* refusal = std::get_if<WpdAgentV2Rejection>(&frame)) return Reject(*refusal, wanted);
            const auto& payload = std::get<WpdAgentFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentMaxFrameBytes) {
                return Reject(WpdAgentV2Rejection::LiveViewFrameTooLarge, wanted);
            }
            return BuildWpdAgentV2FrameResponse(
                wanted.request_id, wanted.camera_alias, payload.frame_number, payload.width,
                payload.height, payload.jpeg);
        }
        case WpdAgentV2Operation::CompositeFrame: {
            auto picture = session_.CompositeFrame();
            if (const auto* refusal = std::get_if<WpdAgentV2Rejection>(&picture)) return Reject(*refusal, wanted);
            const auto& payload = std::get<WpdAgentV2CompositeFramePayload>(picture);
            if (payload.jpeg.size() > kWpdAgentV2MaxCompositeFrameBytes ||
                payload.width > kWpdAgentV2MaxCompositeFrameDimension ||
                payload.height > kWpdAgentV2MaxCompositeFrameDimension) {
                return Reject(WpdAgentV2Rejection::CompositeFrameTooLarge, wanted);
            }
            return BuildWpdAgentV2CompositeFrameResponse(
                wanted.request_id, payload.frame_number, payload.placement_serial, payload.width,
                payload.height, payload.jpeg);
        }
        }
        return Reject(WpdAgentV2Rejection::AgentFailure, wanted);
    }

    Session& session_;
    const std::uint32_t parent_process_id_;
    const ParentAliveFunction parent_alive_;
    const LogFunction log_;

    std::mutex host_mutex_;
    WpdAgentV2PressLedger press_ledger_;
    bool closing_{false};

    std::atomic<bool> stop_{false};
    std::atomic<bool> parent_ended_{false};
    std::atomic<bool> session_faulted_{false};
    std::atomic<unsigned> peer_refused_{0};

    std::mutex shutdown_mutex_;
    bool shutdown_done_{false};
    bool session_closed_{false};
};

// Serves the pipe for the stage 2 dispatcher exactly as RunWpdCameraAgentNamedPipeServer of wpd_camera_agent_dispatcher.hpp serves it for
// stage 1: the same pipe loop (RunNamedPipeServerLoop, which asks PeerAllowed of every client, so only the parent's process is answered), the
// same tick thread and period, the same lifetime, and the session stopped and closed before this returns. Throws only when the loop itself failed,
// and then also after the session was stopped and closed.
template <class Session>
[[nodiscard]] WpdAgentServeResult RunWpdCameraAgentNamedPipeServer(
    std::string_view pipe_name, WpdCameraAgentV2Dispatcher<Session>& dispatcher) {
    wpd_agent_serve_detail::TickThread<WpdCameraAgentV2Dispatcher<Session>> ticker(dispatcher);
    int loop_code = 0;
    std::exception_ptr loop_failure;
    try {
        loop_code = ::a0::phase0::agent_pipe_server::RunNamedPipeServerLoop(
            pipe_name, dispatcher, false, wpd_agent_serve_detail::NoFailureInjection{},
            std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime));
    } catch (...) {
        loop_failure = std::current_exception();
    }
    const bool closed = dispatcher.Shutdown();
    if (loop_failure) std::rethrow_exception(loop_failure);

    WpdAgentServeResult result;
    result.session_closed = closed;
    if (dispatcher.SessionFaulted()) {
        result.end = WpdAgentServeEnd::SessionFaulted;
    } else if (loop_code == ::a0::phase0::agent_pipe_server::kDispatchedDeliveryFailureExitCode) {
        result.end = WpdAgentServeEnd::PipeCut;
    } else if (dispatcher.ParentEnded()) {
        result.end = WpdAgentServeEnd::ParentEnded;
    } else {
        result.end = WpdAgentServeEnd::LifetimeEnded;
    }
    return result;
}

} // namespace a0::phase0::experimental
