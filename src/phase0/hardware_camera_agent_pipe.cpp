#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include "a0/phase0/hardware_camera_agent.hpp"
#include "a0/phase0/dual_hardware_camera_agent.hpp"
#include "a0/phase0/dual_binding_camera_agent.hpp"
#include "a0/phase0/agent_host_lifetime.hpp"
#include "a0/phase0/agent_pipe_server_loop.hpp"
#include "a0/phase0/agent_pipe_timing.hpp"
#include "a0/phase0/worker_preview_dispatcher.hpp"
#include "a0/phase0/nikon_sdk_transport.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// This translation unit connects the generic Windows named-pipe server loop
// (RunNamedPipeServerLoop, defined in agent_pipe_server_loop.hpp) to the
// Single-camera host (RunHardwareCameraAgentNamedPipeServer, declared in
// hardware_camera_agent.hpp), the Dual-camera host
// (RunDualHardwareCameraAgentNamedPipeServer, declared in
// dual_hardware_camera_agent.hpp), the binding host
// (RunDualBindingCameraAgentNamedPipeServer, declared in
// dual_binding_camera_agent.hpp, GitHub Issue #61) and the worker preview host.
// Framing, the current-logon pipe security descriptor, and the bounded response
// delivery-ACK contract are dispatcher-independent and therefore live in that
// header exactly once; each host here is a wrapper, not a copy. The dispatcher
// types are unrelated (no shared base class) and are connected only structurally,
// via the template's use of dispatcher.Handle(), dispatcher.OnIdle(), and
// dispatcher.ShouldStop(). Copying the loop is how the hosts would drift into
// disagreeing about what an oversize frame or a missing acknowledgment means.
namespace a0::phase0 {
namespace {

// The loop itself (RunNamedPipeServerLoop and everything it uses) lives in
// agent_pipe_server_loop.hpp so that the WPD Camera Agent can instantiate it
// without linking this translation unit. It was moved unchanged.
using agent_pipe_server::kDispatchedDeliveryFailureExitCode;
using agent_pipe_server::RunNamedPipeServerLoop;

} // namespace

experimental::WorkerPreviewHostResult experimental::RunWorkerPreviewNamedPipeServer(
    std::string_view pipe_name, NikonSdkTransport& transport, std::string epoch,
    std::string capability, void* inherited_parent_process, std::chrono::milliseconds operation_deadline,
    std::chrono::milliseconds serving_lifetime, std::function<bool()> delegation_authority) {
    const HANDLE parent = static_cast<HANDLE>(inherited_parent_process);
    const auto pid = GetProcessId(parent);
    if (!pid || pid == GetCurrentProcessId() || WaitForSingleObject(parent, 0) != WAIT_TIMEOUT ||
        operation_deadline <= std::chrono::milliseconds(0) || serving_lifetime <= operation_deadline ||
        serving_lifetime > preview_worker_timing::kPreviewSessionLimit)
        throw TransportError("worker_authority_missing", "live inherited controller and bounded lifetimes required");
    // Both lifetimes count from the same origin. The operation deadline only
    // gates commands; the serving lifetime bounds the host loop and is the
    // only expiry that makes OnIdle close the session on its own.
    const auto origin = std::chrono::steady_clock::now();
    const auto operations_end = origin + operation_deadline;
    const auto serving_end = origin + serving_lifetime;
    WorkerPreviewDispatcher dispatcher(transport, std::move(epoch), std::move(capability), pid, GetCurrentProcessId(),
        [parent, serving_end, delegation_authority = std::move(delegation_authority)] {
            return delegation_authority && delegation_authority() &&
                WaitForSingleObject(parent, 0) == WAIT_TIMEOUT && std::chrono::steady_clock::now() < serving_end;
        },
        [operations_end] { return std::chrono::steady_clock::now() < operations_end; });
    int code = kDispatchedDeliveryFailureExitCode;
    try {
        code = RunNamedPipeServerLoop(pipe_name, dispatcher, false,
            HardwareCameraAgentPipeFailureInjectionForTesting{}, serving_lifetime);
    } catch (...) {
        dispatcher.CloseForShutdown();
        return {code, dispatcher.SafeToExit()};
    }
    dispatcher.CloseForShutdown();
    return {!dispatcher.Completed() ? kDispatchedDeliveryFailureExitCode : code,
            dispatcher.SafeToExit()};
}

int RunHardwareCameraAgentNamedPipeServer(
    std::string_view pipe_name,
    HardwareCameraAgentDispatcher& dispatcher,
    bool serve_once,
    HardwareCameraAgentPipeFailureInjectionForTesting failure_injection) {
    // Unchanged from the pre-generalization behavior: a fixed 600s deadline
    // computed once at process start, never extended.
    return RunNamedPipeServerLoop(
        pipe_name,
        dispatcher,
        serve_once,
        failure_injection,
        std::chrono::minutes(10), failure_injection.lifetime_ticks_for_testing);
}

int RunDualHardwareCameraAgentNamedPipeServer(
    std::string_view pipe_name,
    DualHardwareCameraAgentDispatcher& dispatcher,
    bool serve_once,
    DualHardwareCameraAgentPipeFailureInjectionForTesting failure_injection,
    std::optional<std::chrono::milliseconds> lifetime_budget_for_testing,
    AgentHostLifetime* shared_lifetime) {
    // Same fixed-from-launch policy as RunHardwareCameraAgentNamedPipeServer
    // (Orchestrator decision, 2026-08-17): a rolling/idle-extended deadline
    // was considered but rejected as needlessly complex and because it let
    // any steady trickle of requests -- rejected ones included -- keep the
    // process alive indefinitely, which conflicts with the documented
    // 600-second maximum lifetime this host must honor (see
    // docs/HARDWARE_CAMERA_AGENT_DUAL_V2.md). lifetime_budget_for_testing
    // lets contract tests bound the wait for this deadline instead of
    // waiting out the real 600s production budget; production callers never
    // pass it. Pipe-name uniqueness across launches is the launcher's
    // responsibility (see the doc); this host just serves whatever safe
    // pipe name it is given.
    return RunNamedPipeServerLoop(
        pipe_name,
        dispatcher,
        serve_once,
        failure_injection,
        lifetime_budget_for_testing.value_or(std::chrono::minutes(10)),
        failure_injection.lifetime_ticks_for_testing, shared_lifetime);
}

int RunDualBindingCameraAgentNamedPipeServer(
    std::string_view pipe_name,
    DualBindingCameraAgentDispatcher& dispatcher,
    bool serve_once,
    DualBindingCameraAgentPipeFailureInjectionForTesting failure_injection,
    std::optional<std::chrono::milliseconds> lifetime_budget_for_testing,
    AgentHostLifetime* shared_lifetime) {
    // Same fixed-from-launch lifetime as the other two hosts. Binding is if
    // anything the one that most needs it: a session that stays addressable
    // forever is a session an operator can confirm long after they stopped
    // looking at the Live View that justified it.
    return RunNamedPipeServerLoop(
        pipe_name,
        dispatcher,
        serve_once,
        failure_injection,
        lifetime_budget_for_testing.value_or(std::chrono::minutes(10)), {}, shared_lifetime);
}

} // namespace a0::phase0
