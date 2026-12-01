#pragma once

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"

#include <atomic>
#include <mutex>

namespace a0::phase0::experimental {

// The v3 codec, press ledger, and host lock.
template<class Session>
class WpdCameraAgentV3Dispatcher final {
public:
    using ParentAliveFunction = std::function<bool()>;

    WpdCameraAgentV3Dispatcher(Session& session, std::uint32_t parent_process_id, ParentAliveFunction parent_alive)
        : session_(session), parent_process_id_(parent_process_id), parent_alive_(std::move(parent_alive)) {}

    [[nodiscard]] bool PeerAllowed(std::uint32_t process_id) const noexcept {
        return parent_process_id_ != 0 && process_id == parent_process_id_;
    }

    [[nodiscard]] bool ShouldStop() const noexcept { return stop_.load(); }
    void OnIdle() noexcept { (void)ObserveParent(); }
    void PeerRefused() const noexcept {}

    [[nodiscard]] std::string Handle(std::string_view request) {
        try {
            std::lock_guard lock(host_mutex_);
            const bool stopping = ObserveParent() || closing_;
            const auto aliases = stopping ? std::vector<std::string>{} : session_.RegisteredAliases();
            const auto parsed = ParseWpdAgentV3Request(request, aliases);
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
        try {
            session_.StopAndClose();
        } catch (...) {
            closed = false;
        }
        if (!closed) session_faulted_.store(true);
        session_closed_ = closed;
        shutdown_done_ = true;
        return session_closed_;
    }

    [[nodiscard]] bool ParentEnded() const noexcept { return parent_ended_.load(); }
    [[nodiscard]] bool SessionFaulted() const noexcept { return session_faulted_.load(); }

private:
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
        case WpdAgentV3Operation::Press:
            return BuildWpdAgentV3PressAnswer(request, WpdAgentV3JudgePress(request, ledger_, aliases,
                [&] { return session_.Press(request); }));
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
                payload.width, payload.height, payload.jpeg);
        }
        }
        return Failure(request.request_id);
    }

    Session& session_;
    std::uint32_t parent_process_id_;
    ParentAliveFunction parent_alive_;
    std::mutex host_mutex_;
    std::mutex shutdown_mutex_;
    std::atomic_bool stop_{false};
    std::atomic_bool parent_ended_{false};
    std::atomic_bool session_faulted_{false};
    bool closing_{false};
    bool shutdown_done_{false};
    bool session_closed_{false};
    WpdAgentV3PressLedger ledger_;
};

template<class Session>
[[nodiscard]] WpdAgentServeResult RunWpdCameraAgentNamedPipeServer(
    std::string_view pipe_name, WpdCameraAgentV3Dispatcher<Session>& dispatcher, AgentHostLifetime& lifetime) {
    return wpd_agent_serve_detail::ServeWithLifetime(pipe_name, dispatcher,
        std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime), &lifetime);
}

} // namespace a0::phase0::experimental
