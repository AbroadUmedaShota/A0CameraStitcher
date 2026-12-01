#pragma once

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_session.hpp"

#include <atomic>
#include <concepts>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace a0::phase0::experimental {

// The stage 4 dispatcher: the stage 3 dispatcher with the v4 codec, press ledger and host lock, line for line. The log function (optional)
// gets the same fixed lines as the stage 2 and stage 3 dispatchers: the count of refused peers, a session fault in the tick, the beginning
// and the end of the shutdown, and a full table of control presses (the five presses of the calibration are control presses).
template<class Session>
class WpdCameraAgentV4Dispatcher final {
public:
    using LogFunction = std::function<void(std::string_view)>;
    using ParentAliveFunction = std::function<bool()>;

    WpdCameraAgentV4Dispatcher(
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
        try {
            std::lock_guard lock(host_mutex_);
            const bool stopping = ObserveParent() || closing_;
            const auto aliases = stopping ? std::vector<std::string>{} : session_.RegisteredAliases();
            const auto parsed = ParseWpdAgentV4Request(request, aliases);
            if (!parsed.ok) return BuildWpdAgentV4Rejection(parsed.rejection, parsed.request_id);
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

private:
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
        return BuildWpdAgentV4Rejection(WpdAgentV4Rejection::AgentFailure, request_id);
    }

    std::string Answer(const WpdAgentV4Request& request, const std::vector<std::string>& aliases) {
        const auto reject = [&](WpdAgentV4Rejection refusal) {
            return BuildWpdAgentV4Rejection(refusal, request.request_id);
        };
        switch (request.operation) {
        case WpdAgentV4Operation::Hello:
            return BuildWpdAgentV4HelloResponse(request.request_id, MakeWpdAgentV4Hello(
                aliases, session_.StepSizes(), wpd_agent_v4_session_detail::PressRefusalsV4()));
        case WpdAgentV4Operation::State: {
            auto state = session_.State();
            if (const auto* refusal = std::get_if<WpdAgentV4Rejection>(&state)) return reject(*refusal);
            return BuildWpdAgentV4StateResponse(request.request_id, std::get<WpdAgentV4StatePayload>(state), aliases);
        }
        case WpdAgentV4Operation::Press: {
            const auto judgment = WpdAgentV4JudgePress(request, ledger_, aliases, [&] { return session_.Press(request); });
            if (judgment.ledger_outcome == WpdAgentV4PressLedger::Outcome::FreshNotRemembered) {
                Log("agent_press_ledger=control-full press=StopLive remembered=0");
            }
            return BuildWpdAgentV4PressAnswer(request, judgment);
        }
        case WpdAgentV4Operation::Frame: {
            const auto frame = session_.Frame(request.camera_alias);
            if (const auto* refusal = std::get_if<WpdAgentV4Rejection>(&frame)) return reject(*refusal);
            const auto& payload = std::get<WpdAgentFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentMaxFrameBytes) return reject(WpdAgentV4Rejection::LiveViewFrameTooLarge);
            return BuildWpdAgentV4FrameResponse(request.request_id, request.camera_alias, payload.frame_number,
                payload.width, payload.height, payload.jpeg);
        }
        case WpdAgentV4Operation::CompositeFrame: {
            const auto frame = session_.CompositeFrame();
            if (const auto* refusal = std::get_if<WpdAgentV4Rejection>(&frame)) return reject(*refusal);
            const auto& payload = std::get<WpdAgentV2CompositeFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentV2MaxCompositeFrameBytes ||
                payload.width > kWpdAgentV2MaxCompositeFrameDimension ||
                payload.height > kWpdAgentV2MaxCompositeFrameDimension) {
                return reject(WpdAgentV4Rejection::CompositeFrameTooLarge);
            }
            return BuildWpdAgentV4CompositeFrameResponse(request.request_id, payload.frame_number, payload.placement_serial,
                payload.width, payload.height, payload.jpeg);
        }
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
    bool closing_{false};
    bool shutdown_done_{false};
    bool session_closed_{false};
    WpdAgentV4PressLedger ledger_;
};

template<class Session>
[[nodiscard]] WpdAgentServeResult RunWpdCameraAgentNamedPipeServer(
    std::string_view pipe_name, WpdCameraAgentV4Dispatcher<Session>& dispatcher, AgentHostLifetime& lifetime) {
    // The pipe loop asks for the peer check only when the dispatcher has PeerAllowed (an `if constexpr` on its shape), so a dispatcher that
    // lost it or changed its type would silently serve every client. Fixed here: both calls exist and PeerAllowed answers a bool.
    static_assert(requires(WpdCameraAgentV4Dispatcher<Session>& checked) {
        { checked.PeerAllowed(std::uint32_t{}) } -> std::same_as<bool>;
        checked.PeerRefused();
    }, "the pipe loop must be able to ask the dispatcher which peer is allowed and to tell it that a peer was refused");
    return wpd_agent_serve_detail::ServeWithLifetime(pipe_name, dispatcher,
        std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime), &lifetime);
}

} // namespace a0::phase0::experimental
