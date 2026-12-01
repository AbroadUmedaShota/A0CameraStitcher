#pragma once

// Request dispatcher and pipe host of the WPD Camera Agent (Issue #351, stage 1).
//
// What lives here:
//   - WpdCameraAgentDispatcher<Session>: reads one pipe request with the codec
//     (wpd_camera_agent_protocol.hpp), asks the session, and words the answer. The
//     session type is a template argument. There is no runtime way to replace it:
//     no virtual base, no function object, no registry, nothing read from the
//     command line or the environment. The Agent executable instantiates exactly
//     one session type; tests instantiate their own.
//   - RunWpdCameraAgentNamedPipeServer: the public entry. It runs the shared pipe
//     loop (agent_pipe_server_loop.hpp, moved unchanged from the existing hosts),
//     a 50 ms tick thread, and the ending sequence.
//
// This header does not open a camera, read the identity map or send a command.
// What the session does with a press is the session's business. This header only
// guarantees the order in which the session is called.
//
// Threads and the host lock (one mutex, `host_mutex_`):
//   - pipe thread (the caller of the entry): Handle() takes the lock for the whole
//     request, calls the session, builds the answer, releases the lock, and only
//     then does the loop write the answer.
//   - tick thread (every 50 ms): takes the lock and calls session.Tick(); it also
//     watches the parent and begins the ending sequence when the parent is gone.
//   - every call into the session except StopAndClose() happens with the lock held,
//     so a session needs no lock of its own for the state it shares with these
//     two threads. A session has its own workers; those never call back here.
//
// Ending sequence (Shutdown(); it runs once, any later caller waits for it):
//   1. under the lock: `closing_` is set. From now on no request and no tick
//      reaches the session, and the session is called by the ending thread only.
//   2. under the lock: session.RequestStop() (must not block).
//   3. outside the lock: session.StopAndClose() (workers finish their transfers,
//      Stop is sent once, the device is closed).
//   4. the entry returns; the caller releases the process lease after that.
// The sequence starts when the parent is gone (seen by the tick thread, within one
// tick, or by the loop at its next idle check), when the pipe is cut after a
// request was dispatched, when the lifetime budget ends, when the loop throws, or
// when the session faults. It never starts a camera.
//
// Peers: only the parent process may talk to the pipe (the process id of the pipe
// client is compared with the parent's). Any other peer is dropped, counted and
// logged, and the Agent goes on serving. Nothing else changes for a dropped peer.

#include "a0/phase0/agent_pipe_server_loop.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"

#include <atomic>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

// A session answer: the value, or the refusal to word. Anything the session
// cannot do it refuses with one of the codec's fixed refusals.
template <class Value>
using WpdAgentAnswer = std::variant<Value, WpdAgentRejection>;

// What the dispatcher needs from a session. All calls except StopAndClose() are
// made with the host lock held.
//   RegisteredAliases  the registered aliases (hello and the alias check of the
//                      codec). Must not open a camera. Empty means "none known".
//   State              the state payload. Must not open a camera.
//   Press              the press, judged again by the session in its own state.
//                      nullopt: accepted. Otherwise the refusal (normally
//                      PressNotAllowed). Only this call may start a camera.
//   Frame              the newest decoded frame of one registered alias, from
//                      memory. Must not open a camera or send anything.
//   Tick               called every 50 ms.
//   RequestStop        ask the workers to stop. Must not block.
//   StopAndClose       outside the lock, once: finish the workers, Stop once, Close.
template <class Session>
concept WpdAgentSessionType = requires(
    Session& session, WpdAgentPress press, const std::string& alias) {
    { session.RegisteredAliases() } -> std::same_as<std::vector<std::string>>;
    { session.State() } -> std::same_as<WpdAgentAnswer<WpdAgentStatePayload>>;
    { session.Press(press) } -> std::same_as<std::optional<WpdAgentRejection>>;
    { session.Frame(alias) } -> std::same_as<WpdAgentAnswer<WpdAgentFramePayload>>;
    { session.Tick() } -> std::same_as<void>;
    { session.RequestStop() } -> std::same_as<void>;
    { session.StopAndClose() } -> std::same_as<void>;
};

inline constexpr std::chrono::milliseconds kWpdAgentTickPeriod{50};
// Budget of the pipe loop: long, the Agent ends when its parent ends. Provisional.
inline constexpr std::chrono::hours kWpdAgentServeLifetime{12};

enum class WpdAgentServeEnd {
    ParentEnded,
    LifetimeEnded,
    // The pipe failed after a request had been dispatched (the answer was not
    // delivered).
    PipeCut,
    // The session threw out of Tick() or out of the ending sequence.
    SessionFaulted,
};

struct WpdAgentServeResult {
    WpdAgentServeEnd end{WpdAgentServeEnd::LifetimeEnded};
    // True when RequestStop() and StopAndClose() both returned normally.
    bool session_closed{false};
};

template <WpdAgentSessionType Session>
class WpdCameraAgentDispatcher final {
public:
    using LogFunction = std::function<void(std::string_view)>;
    using ParentAliveFunction = std::function<bool()>;

    // `session` must outlive the dispatcher. `parent_alive` returns false once
    // the parent process has ended (it is called from two threads). `log` receives
    // fixed lines that carry no path, no identifier and no peer information.
    WpdCameraAgentDispatcher(
        Session& session, std::uint32_t parent_process_id, ParentAliveFunction parent_alive,
        LogFunction log)
        : session_(session), parent_process_id_(parent_process_id),
          parent_alive_(std::move(parent_alive)), log_(std::move(log)) {}

    WpdCameraAgentDispatcher(const WpdCameraAgentDispatcher&) = delete;
    WpdCameraAgentDispatcher& operator=(const WpdCameraAgentDispatcher&) = delete;

    // ---- the interface the pipe loop reads ----

    // Never throws and never returns an empty string.
    [[nodiscard]] std::string Handle(std::string_view request) noexcept {
        try {
            std::lock_guard<std::mutex> lock(host_mutex_);
            return HandleLocked(request);
        } catch (...) {
            return FailureAnswer(kWpdAgentRejectedRequestId);
        }
    }

    // Called by the loop before every accept. Also looks at the parent, so that the
    // loop ends even if the tick thread were not running.
    void OnIdle() noexcept { (void)ObserveParent(); }

    [[nodiscard]] bool ShouldStop() const noexcept { return stop_.load(); }

    // Only the parent may use the pipe. Called once per connection, before any
    // byte is read.
    [[nodiscard]] bool PeerAllowed(std::uint32_t process_id) const noexcept {
        return parent_process_id_ != 0 && process_id == parent_process_id_;
    }

    // A peer that is not the parent: drop, count, log, keep serving. The loop calls
    // this instead of its transport-failure path (see ProcessOneConnection).
    void PeerRefused() noexcept {
        const unsigned count = peer_refused_.fetch_add(1) + 1U;
        // The first one, then every power of ten, so that a flood does not flood
        // the log as well.
        unsigned power = 1;
        while (power < count && power <= 1'000'000'000U / 10U) power *= 10U;
        if (count == power) Log("agent_peer_refused=" + std::to_string(count));
    }

    // ---- the tick ----

    // One tick (the entry calls this every 50 ms): look at the parent, then let the
    // session run its periodic work under the lock. Never throws.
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

    // ---- the end ----

    // The ending sequence (see the top of this file). Runs once; a second caller
    // waits for the first and gets the same answer. Never throws. Returns true when
    // the session was stopped and closed without an exception.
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
    // True once the parent has ended (and sets the stop flag).
    bool ObserveParent() noexcept {
        if (parent_ended_.load()) return true;
        bool alive = false;
        try {
            alive = parent_alive_ && parent_alive_();
        } catch (...) {
            alive = false;  // fail closed: a parent that cannot be checked is gone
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
            return BuildWpdAgentRejection(WpdAgentRejection::AgentFailure, request_id);
        } catch (...) {
            return std::string(
                R"({"schemaVersion":"a0.camera-agent.wpd-dual.v1","simulation":false,)"
                R"("marker":"WpdDual","requestId":"rejected","success":false,)"
                R"("resultCode":"AgentFailure","payload":{"detail":)"
                R"("the agent could not handle the request"}})");
        }
    }

    // Called with `host_mutex_` held.
    [[nodiscard]] std::string HandleLocked(std::string_view request) {
        if (closing_) {
            // The session belongs to the ending thread now. Answer from the codec
            // alone (no alias is known any more).
            const auto parsed = ParseWpdAgentRequest(request, {});
            return parsed.ok ? FailureAnswer(parsed.request.request_id)
                             : BuildWpdAgentRejection(parsed.rejection, parsed.request_id);
        }
        std::vector<std::string> aliases;
        try {
            aliases = session_.RegisteredAliases();
        } catch (...) {
            return FailureAnswer(kWpdAgentRejectedRequestId);
        }
        const auto parsed = ParseWpdAgentRequest(request, aliases);
        if (!parsed.ok) return BuildWpdAgentRejection(parsed.rejection, parsed.request_id);
        const WpdAgentRequest& wanted = parsed.request;
        try {
            return Answer(wanted, aliases);
        } catch (...) {
            return FailureAnswer(wanted.request_id);
        }
    }

    [[nodiscard]] std::string Reject(WpdAgentRejection rejection, const WpdAgentRequest& wanted) {
        return BuildWpdAgentRejection(rejection, wanted.request_id);
    }

    // The request has the right form. Anything thrown here becomes AgentFailure.
    [[nodiscard]] std::string Answer(
        const WpdAgentRequest& wanted, const std::vector<std::string>& aliases) {
        switch (wanted.operation) {
        case WpdAgentOperation::Hello:
            return BuildWpdAgentHelloResponse(wanted.request_id, aliases);
        case WpdAgentOperation::State: {
            auto state = session_.State();
            if (const auto* refusal = std::get_if<WpdAgentRejection>(&state)) {
                return Reject(*refusal, wanted);
            }
            return BuildWpdAgentStateResponse(
                wanted.request_id, std::get<WpdAgentStatePayload>(state), aliases);
        }
        case WpdAgentOperation::Press: {
            // The id is remembered before the press is judged, whatever the verdict.
            switch (press_ledger_.Remember(wanted.press_id)) {
            case WpdAgentPressLedger::Outcome::Fresh: break;
            case WpdAgentPressLedger::Outcome::AlreadySeen:
                return Reject(WpdAgentRejection::PressAlreadySeen, wanted);
            case WpdAgentPressLedger::Outcome::TableFull:
                return Reject(WpdAgentRejection::PressIdTableFull, wanted);
            case WpdAgentPressLedger::Outcome::Invalid:
                return Reject(WpdAgentRejection::InvalidPressId, wanted);
            }
            if (const auto refusal = session_.Press(wanted.press)) {
                return Reject(*refusal, wanted);
            }
            return BuildWpdAgentPressResponse(wanted.request_id, wanted.press, wanted.press_id);
        }
        case WpdAgentOperation::Frame: {
            auto frame = session_.Frame(wanted.camera_alias);
            if (const auto* refusal = std::get_if<WpdAgentRejection>(&frame)) {
                return Reject(*refusal, wanted);
            }
            const auto& payload = std::get<WpdAgentFramePayload>(frame);
            if (payload.jpeg.size() > kWpdAgentMaxFrameBytes) {
                return Reject(WpdAgentRejection::LiveViewFrameTooLarge, wanted);
            }
            return BuildWpdAgentFrameResponse(
                wanted.request_id, wanted.camera_alias, payload.frame_number, payload.width,
                payload.height, payload.jpeg);
        }
        }
        return Reject(WpdAgentRejection::AgentFailure, wanted);
    }

    Session& session_;
    const std::uint32_t parent_process_id_;
    const ParentAliveFunction parent_alive_;
    const LogFunction log_;

    // Guards session_ (except StopAndClose), press_ledger_ and closing_.
    std::mutex host_mutex_;
    WpdAgentPressLedger press_ledger_;
    bool closing_{false};

    std::atomic<bool> stop_{false};
    std::atomic<bool> parent_ended_{false};
    std::atomic<bool> session_faulted_{false};
    std::atomic<unsigned> peer_refused_{0};

    std::mutex shutdown_mutex_;
    bool shutdown_done_{false};
    bool session_closed_{false};
};

namespace wpd_agent_serve_detail {

// The pipe loop reads these flags from its failure-injection argument. The Agent
// has no injection: all of them are fixed to false and the type has no hook.
struct NoFailureInjection {
    static constexpr bool fail_response_header_write = false;
    static constexpr bool fail_response_body_write = false;
    static constexpr bool fail_delivery_ack_wait = false;
    static constexpr bool fail_response_flush = false;
};

// Runs the tick thread for the lifetime of the object.
template <class Dispatcher>
class TickThread final {
public:
    explicit TickThread(Dispatcher& dispatcher)
        : thread_([&dispatcher](std::stop_token token) {
              std::mutex mutex;
              std::condition_variable_any wake;
              std::unique_lock<std::mutex> lock(mutex);
              while (!token.stop_requested()) {
                  dispatcher.Tick();
                  (void)wake.wait_for(lock, token, kWpdAgentTickPeriod, [] { return false; });
              }
          }) {}

private:
    std::jthread thread_;  // requests the stop and joins in its destructor
};

// The lifetime is a parameter only so that a test can end the loop quickly; the
// Agent executable calls the two-argument entry below, which fixes it.
template <class Dispatcher>
[[nodiscard]] WpdAgentServeResult ServeWithLifetime(
    std::string_view pipe_name, Dispatcher& dispatcher, std::chrono::milliseconds lifetime,
    AgentHostLifetime* shared_lifetime = nullptr) {
    TickThread<Dispatcher> ticker(dispatcher);
    int loop_code = 0;
    std::exception_ptr loop_failure;
    try {
        loop_code = ::a0::phase0::agent_pipe_server::RunNamedPipeServerLoop(
            pipe_name, dispatcher, false, NoFailureInjection{}, lifetime, {}, shared_lifetime);
    } catch (...) {
        loop_failure = std::current_exception();
    }
    // Whatever ended the loop, the session is stopped and closed before this
    // function returns, and so before the caller can release the lease.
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

} // namespace wpd_agent_serve_detail

// Serves the pipe until the parent ends, the lifetime budget ends, the pipe is cut
// after a dispatch, or the session faults; then stops and closes the session and
// returns. Throws only when the loop itself failed (for example, the pipe could
// not be created), and then also after the session was stopped and closed.
template <class Session>
[[nodiscard]] WpdAgentServeResult RunWpdCameraAgentNamedPipeServer(
    std::string_view pipe_name, WpdCameraAgentDispatcher<Session>& dispatcher) {
    return wpd_agent_serve_detail::ServeWithLifetime(
        pipe_name, dispatcher,
        std::chrono::duration_cast<std::chrono::milliseconds>(kWpdAgentServeLifetime));
}

} // namespace a0::phase0::experimental
