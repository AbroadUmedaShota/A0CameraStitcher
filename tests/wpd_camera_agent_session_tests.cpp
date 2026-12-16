// Contracts of the session of the WPD Camera Agent (wpd_camera_agent_session.hpp): what state and press say, what a press may start, how a
// session ends, and that nothing starts by itself. The camera is a fake that runs a worker thread and publishes frames; the backend is a
// fake that counts how often the bodies were looked for. No device, no camera, no lease, no identity map file and no pipe is touched.
//
// Fixed here: nothing opens a body or starts a worker until an allowed StartLive press (not at construction, hello, state, frame or tick);
// the bodies are looked for by the starter thread of that press only, never on the thread that made the press and never again after a
// failure; the press returns while the bodies are being looked for, and state, the ending and a stop press are not held up by it; a press is judged again in
// the state of the session now; a failure stays on display until a StopLive press acknowledges it and never starts a new session; an ended
// session is not reused; the tick observes worker and watchdog completion, and the ending reports an unconfirmed close if either is
// still running; every sentence that leaves the session is allowed text; the session behind the real dispatcher answers a repeated
// press id and a press that is not allowed with the codec's refusals.
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_identity.hpp"

#include <Windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
// The core keeps functions that this test does not call (it opens no device).
#pragma warning(disable : 4505)
namespace {
std::mutex log_mutex;
std::vector<std::string> log_lines;
void Log(const std::string& value) {
    std::lock_guard lock(log_mutex);
    log_lines.push_back(value);
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
#include "a0/phase0/experimental/wpd_product_live_camera.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_session.hpp"

int failures = 0, checks = 0;
void check(bool value, const char* what = "") {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED check " << checks << " " << what << "\n";
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The fake world: what the backend answers, how the fake cameras behave, and what happened.
// ---------------------------------------------------------------------------------------------------------------------
enum class Mode { Live, FailSecond, Stall, CloseFails };

struct World {
    std::atomic<int> read_aliases{0}, discover_calls{0}, cameras_made{0}, cameras_gone{0}, cancel_calls{0}, ended_workers{0};
    std::atomic<Mode> mode{Mode::Live};
    std::atomic<bool> release_stall{false};
    std::atomic<bool> discover_throws{false};
    // A plain exception whose text looks like an identity, a path and a system code: none of it may reach the log (#462).
    std::atomic<bool> discover_throws_text{false};
    // A look refused with the fixed word of this cause (a LiveLookRefusal), or -1 for none.
    std::atomic<int> discover_refusal{-1};
    std::atomic<bool> hold_discover{false};
    std::atomic<int> discover_entered{0}, discover_returned{0};
    std::atomic<bool> hold_cancel{false}, cancel_entered{false}, cancel_returned{false};
    // The fake workers pass both barriers of the shutdown stages, as the core's worker does (#460). The second camera comes late, so a
    // camera that passes before the other one arrived shows that the barrier was told a worker was missing.
    std::atomic<bool> use_stages{false};
    std::atomic<int> drain_arrivals{0}, min_arrivals_at_pass{99};
    std::atomic<std::size_t> camera_count_seen{0};  // LivePairShared::camera_count that the last camera was made with
    std::mutex mutex;
    std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    std::vector<RegisteredCamera> found{{"CAM-A", L"body-a"}, {"CAM-B", L"body-b"}};
    std::vector<std::thread::id> discover_threads, run_threads, cancel_threads;
    std::vector<std::string> run_aliases, made_aliases;
    std::vector<unsigned char> jpeg{0xff, 0xd8, 0x01, 0x02, 0x03, 0x04, 0xff, 0xd9};
    UINT width{16}, height{12};
};
World world;
void ResetWorld() {
    world.read_aliases = 0;
    world.discover_calls = 0;
    world.cameras_made = 0;
    world.cameras_gone = 0;
    world.cancel_calls = 0;
    world.ended_workers = 0;
    world.mode = Mode::Live;
    world.release_stall = false;
    world.discover_throws = false;
    world.discover_throws_text = false;
    world.discover_refusal = -1;
    world.hold_discover = false;
    world.discover_entered = 0;
    world.discover_returned = 0;
    world.hold_cancel = false;
    world.cancel_entered = false;
    world.cancel_returned = false;
    world.use_stages = false;
    world.drain_arrivals = 0;
    world.min_arrivals_at_pass = 99;
    world.camera_count_seen = 0;
    std::lock_guard lock(world.mutex);
    world.aliases = {"CAM-A", "CAM-B"};
    world.found = {{"CAM-A", L"body-a"}, {"CAM-B", L"body-b"}};
    world.discover_threads.clear();
    world.run_threads.clear();
    world.cancel_threads.clear();
    world.run_aliases.clear();
    world.made_aliases.clear();
    world.jpeg = {0xff, 0xd8, 0x01, 0x02, 0x03, 0x04, 0xff, 0xd9};
    world.width = 16;
    world.height = 12;
    std::lock_guard log_lock(log_mutex);
    log_lines.clear();
}

struct FakeBackend {
    std::vector<std::string> ReadRegisteredAliases() {
        ++world.read_aliases;
        std::lock_guard lock(world.mutex);
        return world.aliases;
    }
    std::vector<RegisteredCamera> Discover() {
        ++world.discover_calls;
        {
            std::lock_guard lock(world.mutex);
            world.discover_threads.push_back(std::this_thread::get_id());
        }
        ++world.discover_entered;
        while (world.hold_discover) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (world.discover_throws) throw std::runtime_error("no bodies");
        if (world.discover_throws_text) throw std::runtime_error("serial 0123456789 C:\\Users\\someone\\map.json hr=0x80070005");
        if (world.discover_refusal >= 0) throw LiveLookRefused(static_cast<LiveLookRefusal>(world.discover_refusal.load()));
        std::vector<RegisteredCamera> result;
        {
            std::lock_guard lock(world.mutex);
            result = world.found;
        }
        ++world.discover_returned;
        return result;
    }
};

struct FakeCamera {
    struct DecodedJpeg {
        std::vector<unsigned char> bytes;
        std::uint64_t number{};
        UINT width{}, height{};
    };
    FakeCamera(LivePairShared& shared, std::string camera_alias, std::wstring camera_id)
        : stopping(shared.stopping), shutdown(shared.shutdown), alias(std::move(camera_alias)), id(std::move(camera_id)) {
        ++world.cameras_made;
        world.camera_count_seen = shared.camera_count;
        std::lock_guard lock(world.mutex);
        world.made_aliases.push_back(alias);
    }
    ~FakeCamera() { ++world.cameras_gone; }
    std::atomic<bool>& stopping;
    PreviewShutdownStages& shutdown;
    std::string alias;
    std::wstring id;
    std::wstring failure_status{L"映像取得・制御に失敗しました"};
    std::mutex mutex;
    std::uint64_t frames{};
    Clock::time_point first{}, last{};
    bool opened{}, start_attempted{}, stopped{}, closed{};
    std::atomic<bool> done{}, failed{};
    std::optional<DecodedJpeg> jpeg;

    std::optional<DecodedJpeg> LatestJpeg() {
        std::lock_guard lock(mutex);
        return jpeg;
    }
    void CancelStalled() {
        ++world.cancel_calls;
        {
            std::lock_guard lock(world.mutex);
            world.cancel_threads.push_back(std::this_thread::get_id());
        }
        if (world.hold_cancel) {
            world.cancel_entered = true;
            while (world.hold_cancel) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            world.cancel_returned = true;
        }
    }
    // A worker in the shape of the core's: open, run until the stop flag, stop once, close, then done.
    void Run() {
        {
            std::lock_guard lock(world.mutex);
            world.run_threads.push_back(std::this_thread::get_id());
            world.run_aliases.push_back(alias);
        }
        opened = true;
        start_attempted = true;
        const bool is_second = alias == "CAM-B";
        while (!stopping) {
            {
                std::lock_guard lock(mutex);
                const auto now = Clock::now();
                if (!frames) first = now;
                last = now;
                ++frames;
                std::lock_guard world_lock(world.mutex);
                jpeg = DecodedJpeg{world.jpeg, frames, world.width, world.height};
            }
            if (world.mode == Mode::FailSecond && is_second && frames >= 2) {
                {
                    std::lock_guard lock(mutex);
                    failure_status = L"カメラ側でライブビューが終了しました。自動終了設定・電池・温度を確認してください";
                }
                failed = true;
                stopping = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (world.mode == Mode::Stall) {
            while (!world.release_stall) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (world.use_stages) {
            // The core's order: the transfers are drained, then the stops are attempted, each when every worker of the run arrived.
            if (alias == "CAM-B") std::this_thread::sleep_for(std::chrono::milliseconds(60));
            ++world.drain_arrivals;
            shutdown.TransfersDrained();
            const int seen = world.drain_arrivals.load();
            int current = world.min_arrivals_at_pass.load();
            while (seen < current && !world.min_arrivals_at_pass.compare_exchange_weak(current, seen)) {
            }
            shutdown.StopsAttempted();
        }
        stopped = true;
        closed = world.mode != Mode::CloseFails;
        if (!closed) failed = true;
        ++world.ended_workers;
        done = true;
    }
};

using Session = WpdCameraAgentSession<FakeCamera, FakeBackend>;

// The tick is the host's: it comes from the thread that drives the session in this test.
template<class Predicate>
bool PumpUntil(Session& session, Predicate&& predicate, int timeout_ms = 5000) {
    const auto limit = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < limit) {
        session.Tick();
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

template<class Predicate>
bool WaitFor(Predicate&& predicate, int timeout_ms = 5000) {
    const auto limit = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < limit) {
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

WpdAgentStatePayload StateOf(Session& session) {
    auto answer = session.State();
    if (const auto* state = std::get_if<WpdAgentStatePayload>(&answer)) return *state;
    return {};
}
bool CamerasAre(Session& session, WpdAgentCameraState first, WpdAgentCameraState second) {
    const auto state = StateOf(session);
    return state.cameras.size() == 2 && state.cameras[0].state == first && state.cameras[1].state == second;
}
bool StartAllowed(Session& session) {
    const auto state = StateOf(session);
    return state.presses.size() == 2 && state.presses[0].allowed;
}
bool StopAllowed(Session& session) {
    const auto state = StateOf(session);
    return state.presses.size() == 2 && state.presses[1].allowed;
}
bool Refused(const std::optional<WpdAgentRejection>& answer) {
    return answer && *answer == WpdAgentRejection::PressNotAllowed;
}
int LogCount(const char* needle) {
    std::lock_guard lock(log_mutex);
    int count = 0;
    for (const auto& line : log_lines) if (line.find(needle) != std::string::npos) ++count;
    return count;
}
// The lines that are exactly `line`.
int LogLineCount(const std::string& line) {
    std::lock_guard lock(log_mutex);
    return static_cast<int>(std::count(log_lines.begin(), log_lines.end(), line));
}
void WaitForEnded(int workers) {
    const auto limit = Clock::now() + std::chrono::seconds(5);
    while (world.ended_workers < workers && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

// ---------------------------------------------------------------------------------------------------------------------

void TypeShape() {
    static_assert(WpdAgentSessionType<Session>, "the session is what the dispatcher needs");
    static_assert(WpdAgentLiveCamera<ProductLiveCamera>, "the product camera is what the session needs");
    static_assert(WpdAgentBackend<ProductAgentBackend>);
    static_assert(WpdAgentSessionType<WpdCameraAgentSession<ProductLiveCamera, ProductAgentBackend>>, "the agent's session fits the dispatcher");
    static_assert(!std::is_copy_constructible_v<Session> && !std::is_move_constructible_v<Session>);
    check(true, "type shape is fixed at compile time");
}

void SentencesAreAllowedText() {
    for (const char* text : {kAgentReasonRunning, kAgentReasonStarting, kAgentReasonStopping, kAgentReasonStopped, kAgentReasonNotTwo, kAgentReasonAcknowledge,
             kAgentReasonBlocked, kAgentReasonClosing, kAgentFailureDiscover, kAgentFailureBlocked, kAgentFailureGeneric})
        check(IsValidWpdAgentText(text), text);
    check(IsValidWpdAgentText(LiveUtf8FromUtf16(L"電池不足で開始できません。充電済み電池を確認してください")), "a worker sentence is allowed text");
}

// Nothing opens a body or starts a worker until a press says so.
void NothingStartsByItself() {
    ResetWorld();
    Session session;
    check(session.RegisteredAliases() == (std::vector<std::string>{"CAM-A", "CAM-B"}), "the registered aliases are the backend's");
    for (int i = 0; i < 5; ++i) (void)session.RegisteredAliases();
    check(world.read_aliases == 1, "the identity map is read once");
    const auto state = StateOf(session);
    check(state.cameras.size() == 2 && state.cameras[0].alias == "CAM-A" && state.cameras[1].alias == "CAM-B", "state lists the registered cameras");
    check(CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped), "both cameras stopped at the start");
    check(state.cameras[0].frame_count == 0 && !state.cameras[0].frame_age_ms && state.cameras[0].failure_text.empty(), "no frames, no failure");
    check(StartAllowed(session) && !StopAllowed(session), "StartLive allowed, StopLive not");
    check(!state.presses[1].reason.empty() && state.presses[0].reason.empty(), "a reason exactly when a press is not allowed");
    const auto frame = session.Frame("CAM-A");
    check(std::holds_alternative<WpdAgentRejection>(frame) && std::get<WpdAgentRejection>(frame) == WpdAgentRejection::LiveViewFrameUnavailable,
        "no frame while nothing runs");
    for (int i = 0; i < 30; ++i) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(world.discover_calls == 0 && world.cameras_made == 0, "no body looked for, no camera made, whatever was asked and however long it waited");
    check(world.run_threads.empty() && world.cancel_calls == 0, "no worker and no watchdog call without a session");
    check(Refused(session.Press(WpdAgentPress::StopLive)), "StopLive is refused while nothing runs");
    check(world.discover_calls == 0, "a refused press looks for nothing");
    session.RequestStop();
    session.StopAndClose();
    check(world.discover_calls == 0 && world.cameras_made == 0, "ending an idle session opens nothing");
}

// Start, stop, start again: each start is a press; the bodies are looked for in the press, on its thread; nothing restarts by itself.
void StartStopStart() {
    ResetWorld();
    Session session;
    world.hold_discover = true;
    const auto pressed_at = Clock::now();
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(Clock::now() - pressed_at < std::chrono::seconds(1), "the press returns while the bodies are being looked for");
    check(WaitFor([&] { return world.discover_entered == 1; }), "the bodies are being looked for");
    check(world.discover_threads.size() == 1 && world.discover_threads[0] != std::this_thread::get_id(),
        "on a thread of its own, not the one that made the press");
    check(CamerasAre(session, WpdAgentCameraState::Starting, WpdAgentCameraState::Starting) && !StartAllowed(session) && StopAllowed(session),
        "meanwhile both cameras say starting; StopLive may cancel, StartLive may not");
    check(StateOf(session).presses[0].reason == kAgentReasonStarting, "the reason says that the Live is starting");
    check(Refused(session.Press(WpdAgentPress::StartLive)) && world.cameras_made == 0, "a second StartLive is refused and nothing is made yet");
    world.hold_discover = false;
    check(PumpUntil(session, [&] { return world.run_threads.size() == 2; }), "both workers run");
    check(world.discover_calls == 1, "the bodies were looked for once");
    check(world.run_threads[0] != world.run_threads[1] && world.run_threads[0] != std::this_thread::get_id() &&
              world.run_threads[1] != std::this_thread::get_id() && world.run_threads[0] != world.discover_threads[0] &&
              world.run_threads[1] != world.discover_threads[0], "each worker on a thread of its own");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "both cameras live");
    check(!StartAllowed(session) && StopAllowed(session), "while running: StopLive allowed, StartLive not");
    check(StateOf(session).presses[0].reason == kAgentReasonRunning, "the reason says that the Live is running");
    const auto frame = session.Frame("CAM-A");
    const auto* payload = std::get_if<WpdAgentFramePayload>(&frame);
    check(payload && payload->jpeg == world.jpeg && payload->frame_number >= 1 && payload->width == 16 && payload->height == 12 &&
              payload->camera_alias == "CAM-A", "the frame is the camera's decoded JPEG with its number and size");
    const auto other = session.Frame("CAM-Z");
    check(std::holds_alternative<WpdAgentRejection>(other), "no frame for an alias that runs nowhere");
    check(Refused(session.Press(WpdAgentPress::StartLive)), "a second StartLive is refused");
    check(world.discover_calls == 1 && world.cameras_made == 2, "the refused press looked for nothing and made nothing");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "StopLive is accepted");
    check(Refused(session.Press(WpdAgentPress::StopLive)), "a second StopLive is refused while the stop is under way");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session); }),
        "both stopped and the session settled");
    check(StartAllowed(session) && !StopAllowed(session), "stopped: StartLive allowed again");
    check(StateOf(session).cameras[0].frame_count == 0, "the counters belong to the session that ended");
    // Nothing starts it again, however long it waits.
    for (int i = 0; i < 40; ++i) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(world.discover_calls == 1 && world.cameras_made == 2 && world.run_threads.size() == 2, "no automatic restart");
    check(LogCount("live_session_finished closed=1 failed=0") == 1, "the end of the session is logged once");
    // The next session is the next press, with new cameras.
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted again");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live again");
    check(world.discover_calls == 2 && world.cameras_made == 4, "a second press: a second look for the bodies and two new cameras");
    check(StateOf(session).cameras[0].frame_count >= 1, "frames are counted from the start of the new session");
    session.RequestStop();
    session.StopAndClose();
    check(world.ended_workers == 4, "all four workers ended");
    check(!world.cancel_threads.empty() &&
              std::none_of(world.cancel_threads.begin(), world.cancel_threads.end(), [](auto id) { return id == std::this_thread::get_id(); }),
        "the watchdog ran outside the tick thread");
}

// A camera that fails stays on display until a StopLive press acknowledges it. Nothing starts a new session meanwhile or afterwards.
void FailureStaysUntilAcknowledged() {
    ResetWorld();
    world.mode = Mode::FailSecond;
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Failed); }),
        "the second camera failed, the first one stopped");
    check(PumpUntil(session, [&] { return StopAllowed(session); }), "when every worker ended, StopLive is allowed (it acknowledges)");
    const auto state = StateOf(session);
    check(!state.cameras[1].failure_text.empty() && IsValidWpdAgentText(state.cameras[1].failure_text), "the failure has an allowed sentence");
    check(state.cameras[0].failure_text.empty(), "the camera that did not fail has none");
    check(Refused(session.Press(WpdAgentPress::StartLive)), "StartLive is refused while the failure is on display");
    check(!StartAllowed(session) && StateOf(session).presses[0].reason == kAgentReasonAcknowledge, "and says why");
    check(StopAllowed(session), "StopLive acknowledges");
    for (int i = 0; i < 40; ++i) {
        session.Tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check(world.discover_calls == 1 && world.cameras_made == 2, "no automatic restart after a failure");
    check(CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Failed), "the failure is still on display");
    check(std::holds_alternative<WpdAgentRejection>(session.Frame("CAM-A")) && std::holds_alternative<WpdAgentRejection>(session.Frame("CAM-B")),
        "no frame of a stopped or failed camera");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "the acknowledgement is accepted");
    check(CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session), "cleared: both stopped, start allowed");
    check(world.discover_calls == 1, "the acknowledgement did not look for bodies");
    session.RequestStop();
    session.StopAndClose();
}

// The bodies cannot be found: the press is accepted, nothing runs, the failure shows, and nothing is tried again by itself. What was found
// must be a part of the registered aliases in their order, with an id each, and at least one body; one body alone is no failure (see
// OneBodyFound). The screen's sentence is the same for every cause; the log line carries the cause as one fixed word and no text of an
// exception (#462).
void DiscoverFailures() {
    // The cause that the log line says, per variant (#462): the look's own fixed word when it refused with one, "placement" when what it
    // found does not fit the aliases, and "other" for any other exception, whatever its text.
    const char* const words[] = {"other", "placement", "placement", "placement", "placement", "placement", "placement",
                                 "none-found", "duplicate", "registration", "bus", "other"};
    for (int variant = 0; variant < 12; ++variant) {
        ResetWorld();
        if (variant == 7) world.discover_refusal = static_cast<int>(LiveLookRefusal::NoneFound);
        if (variant == 8) world.discover_refusal = static_cast<int>(LiveLookRefusal::Duplicate);
        if (variant == 9) world.discover_refusal = static_cast<int>(LiveLookRefusal::Registration);
        if (variant == 10) world.discover_refusal = static_cast<int>(LiveLookRefusal::Bus);
        if (variant == 11) world.discover_throws_text = true;
        if (variant == 0) world.discover_throws = true;
        if (variant == 1) world.found = {};
        if (variant == 2) world.found = {{"CAM-B", L"body-b"}, {"CAM-A", L"body-a"}};
        if (variant == 3) world.found = {{"CAM-A", L"body-a"}, {"CAM-B", L""}};
        if (variant == 4) world.found = {{"CAM-Z", L"body-z"}};
        if (variant == 5) world.found = {{"CAM-A", L"body-a"}, {"CAM-A", L"body-a"}};
        if (variant == 6) world.found = {{"CAM-A", L""}};
        Session session;
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "the press is accepted");
        check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Failed, WpdAgentCameraState::Failed); }),
            "both cameras show the failure");
        check(world.discover_calls == 1 && world.cameras_made == 0 && world.run_threads.empty(), "the bodies were looked for; nothing was made");
        check(LogCount("live_start_failed=bodies") == 1 && LogCount("live_session_started") == 0, "the failure is logged once and no session started");
        check(LogLineCount(std::string("live_start_failed=bodies reason=") + words[variant]) == 1, "the line says the cause as one fixed word");
        check(LogCount("0123456789") == 0 && LogCount("someone") == 0 && LogCount("map.json") == 0 && LogCount("0x8007") == 0 && LogCount("no bodies") == 0,
            "no text of an exception, identity, path or code is in the log");
        check(session.AbsentAliases().empty(), "no session, so no absent alias is said");
        const auto state = StateOf(session);
        check(state.cameras[0].failure_text == kAgentFailureDiscover && IsValidWpdAgentText(state.cameras[0].failure_text), "with a fixed sentence");
        check(!StartAllowed(session) && StopAllowed(session), "start refused until acknowledged");
        check(Refused(session.Press(WpdAgentPress::StartLive)), "a second StartLive is refused");
        for (int i = 0; i < 20; ++i) session.Tick();
        check(world.discover_calls == 1, "not looked for again by itself");
        check(!session.Press(WpdAgentPress::StopLive).has_value(), "acknowledged");
        check(CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session), "stopped, start allowed again");
        session.RequestStop();
        session.StopAndClose();
    }
}

// Only a pair can be started; one or no registered body is not a pair.
void NotTwoRegistered() {
    ResetWorld();
    world.aliases = {"CAM-A"};
    Session one;
    const auto state = StateOf(one);
    check(state.cameras.size() == 1 && state.cameras[0].alias == "CAM-A", "one registered camera is listed");
    check(!StartAllowed(one) && state.presses[0].reason == kAgentReasonNotTwo, "start is not allowed, with a reason");
    check(Refused(one.Press(WpdAgentPress::StartLive)) && world.discover_calls == 0, "the press is refused without looking for bodies");
    ResetWorld();
    world.aliases = {};
    Session none;
    const auto answer = none.State();
    check(std::holds_alternative<WpdAgentRejection>(answer) && std::get<WpdAgentRejection>(answer) == WpdAgentRejection::AgentFailure,
        "no registered camera: state is a refusal");
    check(none.RegisteredAliases().empty(), "and no alias is offered");
    check(Refused(none.Press(WpdAgentPress::StartLive)) && world.discover_calls == 0, "no press starts anything");
}

// A copy of one of the fake world's lists, taken under the world's lock.
std::vector<std::string> Copy(const std::vector<std::string>& values) {
    std::lock_guard lock(world.mutex);
    return values;
}

// One registered body is not on the bus (#460): the Live goes on with the other one. The body that was not found has no camera and no worker,
// nothing is opened or sent for it, its camera says stopped with no frame and no failure sentence, and the shutdown of the one worker is not
// held up for a second one (the fake workers pass both barriers of the shutdown stages: a run that was not told of the missing worker would
// never end). The look for the bodies decides once for the session, and the next press looks again.
void OneBodyFound() {
    for (int variant = 0; variant < 2; ++variant) {
        const bool first_present = variant == 0;
        const std::string present = first_present ? "CAM-A" : "CAM-B";
        const std::string absent = first_present ? "CAM-B" : "CAM-A";
        ResetWorld();
        world.use_stages = true;
        world.found = {first_present ? RegisteredCamera{"CAM-A", L"body-a"} : RegisteredCamera{"CAM-B", L"body-b"}};
        world.hold_discover = true;
        Session session;
        check(session.AbsentAliases().empty(), "before any start nothing is absent");
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
        check(WaitFor([&] { return world.discover_entered == 1; }), "the bodies are being looked for");
        check(session.AbsentAliases().empty(), "while the bodies are being looked for nothing is said to be absent");
        world.hold_discover = false;
        check(PumpUntil(session, [&] { return Copy(world.run_aliases).size() == 1; }), "one worker runs");
        // The mutex of the session is free only when the starter has come back: what follows reads the finished start.
        check(session.AbsentAliases() == (std::vector<std::string>{absent}), "the alias that was not found is said, and only that");
        check(world.discover_calls == 1 && world.cameras_made == 1, "the bodies were looked for once and one camera was made");
        check(world.camera_count_seen == 1, "the workers wait for the bodies that are there: the count is one");
        check(Copy(world.made_aliases) == (std::vector<std::string>{present}) && Copy(world.run_aliases) == (std::vector<std::string>{present}),
            "no camera is made and no worker runs for the body that was not found");
        check(LogLineCount("live_session_started cameras=1 absent=" + absent) == 1 && LogCount("live_start_failed") == 0,
            "the start line says how many cameras and which alias is absent, by alias only");
        check(PumpUntil(session, [&] { return StateOf(session).cameras.size() == 2 && StateOf(session).cameras[first_present ? 0 : 1].state == WpdAgentCameraState::Live; }),
            "the camera that is there goes live");
        const auto state = StateOf(session);
        const auto& present_status = state.cameras[first_present ? 0 : 1];
        const auto& absent_status = state.cameras[first_present ? 1 : 0];
        check(state.cameras.size() == 2 && state.cameras[0].alias == "CAM-A" && state.cameras[1].alias == "CAM-B", "both registered cameras are listed, in order");
        check(present_status.alias == present && present_status.frame_count >= 1 && present_status.failure_text.empty(), "the camera that is there has frames");
        check(absent_status.alias == absent && absent_status.state == WpdAgentCameraState::Stopped && absent_status.frame_count == 0 &&
                  !absent_status.frame_age_ms && absent_status.failure_text.empty(),
            "the camera that was not found says stopped, with no frame, no age and no failure sentence");
        check(!StartAllowed(session) && StopAllowed(session) && state.presses[0].reason == kAgentReasonRunning, "while running: StopLive allowed, StartLive not, as for a pair");
        const auto absent_frame = session.Frame(absent);
        check(std::holds_alternative<WpdAgentRejection>(absent_frame) &&
                  std::get<WpdAgentRejection>(absent_frame) == WpdAgentRejection::LiveViewFrameUnavailable,
            "no frame for the body that was not found");
        const auto present_frame = session.Frame(present);
        const auto* payload = std::get_if<WpdAgentFramePayload>(&present_frame);
        check(payload && payload->camera_alias == present && payload->jpeg == world.jpeg, "the frame of the camera that is there is answered");
        check(PumpUntil(session, [&] { return world.cancel_calls > 0; }), "the watchdog goes on past the empty slot");
        // The ending of the session: StopLive, and the one worker passes both barriers by itself.
        check(!session.Press(WpdAgentPress::StopLive).has_value(), "StopLive is accepted");
        check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session); }),
            "the Live stops by the ordinary stop, and the pair is settled");
        check(world.ended_workers == 1 && world.min_arrivals_at_pass == 1, "the one worker ended, and did not wait for a second one at the barrier");
        check(session.AbsentAliases().empty(), "after the end nothing is absent");
        check(LogLineCount("live_session_finished closed=1 failed=0") == 1, "the session was settled once, closed");
        check(LogCount("simultaneous_overlap_seconds") == 0, "one camera has no overlap line");
        // The next press looks again. This time both bodies are there: the session is the one of a pair.
        world.found = {{"CAM-A", L"body-a"}, {"CAM-B", L"body-b"}};
        world.drain_arrivals = 0;
        world.min_arrivals_at_pass = 99;
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted again");
        check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "both cameras live now");
        check(session.AbsentAliases().empty() && world.camera_count_seen == 2 && world.discover_calls == 2, "a new look found both bodies, and nothing is absent");
        check(LogLineCount("live_session_started cameras=2") == 1, "the line of a pair has no absent alias");
        session.RequestStop();
        session.StopAndClose();
        check(world.ended_workers == 3 && world.min_arrivals_at_pass == 2, "the ending closed all workers, and the pair's workers waited for each other");
    }
}

// The pair as before (#460): with both bodies found there is no empty slot, the workers wait for each other at the shutdown stages (no
// missing worker was told), the count is two, and the lines are the ones of a pair.
void BothBodiesAsBefore() {
    ResetWorld();
    world.use_stages = true;
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "both cameras live");
    check(session.AbsentAliases().empty(), "nothing is absent");
    check(world.camera_count_seen == 2 && world.cameras_made == 2 && world.run_threads.size() == 2, "two cameras, two workers, a count of two");
    check(Copy(world.made_aliases) == (std::vector<std::string>{"CAM-A", "CAM-B"}), "in the registered order");
    check(LogLineCount("live_session_started cameras=2") == 1 && LogCount("absent") == 0, "the start line is the line of a pair, with no absent alias");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "StopLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session); }),
        "stopped");
    check(world.ended_workers == 2 && world.min_arrivals_at_pass == 2, "the first worker waited for the second at the barrier: no worker was told missing");
    check(LogCount("simultaneous_overlap_seconds=") == 1 && LogLineCount("live_session_finished closed=1 failed=0") == 1, "the summary and the end are the ones of a pair");
    session.RequestStop();
    session.StopAndClose();
}

// The only camera that is there fails: the failure shows on that camera, the camera that was not found stays stopped and has no sentence, and
// the acknowledgement clears it.
void OnlyBodyFails() {
    ResetWorld();
    world.mode = Mode::FailSecond;
    world.found = {{"CAM-B", L"body-b"}};
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Failed); }),
        "the camera that is there failed, the other one is stopped");
    check(PumpUntil(session, [&] { return StopAllowed(session); }), "when the worker ended, StopLive is allowed (it acknowledges)");
    const auto state = StateOf(session);
    check(!state.cameras[1].failure_text.empty() && IsValidWpdAgentText(state.cameras[1].failure_text), "the failure has an allowed sentence");
    check(state.cameras[0].failure_text.empty() && state.cameras[0].frame_count == 0, "the camera that was not found has none, and no frame");
    check(Refused(session.Press(WpdAgentPress::StartLive)) && StateOf(session).presses[0].reason == kAgentReasonAcknowledge, "StartLive is refused while the failure shows");
    check(session.AbsentAliases().empty(), "a session that ended is not said to have an absent alias");
    check(world.ended_workers == 1, "the one worker ended");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "the acknowledgement is accepted");
    check(CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session), "cleared: both stopped, start allowed");
    session.RequestStop();
    session.StopAndClose();
}

// A session whose close was not confirmed ends the use of the agent in this process.
void CloseNotConfirmed() {
    ResetWorld();
    world.mode = Mode::CloseFails;
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "StopLive is accepted");
    check(PumpUntil(session, [&] { return StateOf(session).cameras[0].failure_text == kAgentFailureBlocked; }),
        "the cameras show the blocked sentence after the workers ended without a confirmed close");
    check(CamerasAre(session, WpdAgentCameraState::Failed, WpdAgentCameraState::Failed), "both failed");
    check(!StartAllowed(session) && !StopAllowed(session) && StateOf(session).presses[0].reason == kAgentReasonBlocked, "no press is allowed");
    check(Refused(session.Press(WpdAgentPress::StartLive)) && Refused(session.Press(WpdAgentPress::StopLive)), "and both are refused");
    check(world.discover_calls == 1 && world.cameras_made == 2, "no new session");
    session.RequestStop();
    bool threw = false;
    try { session.StopAndClose(); } catch (const std::exception&) { threw = true; }
    check(threw, "the ending reports that the session was not confirmed closed");
}

// The ending: no press after RequestStop; StopAndClose waits for the workers.
void EndingWaitsForTheWorkers() {
    ResetWorld();
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live");
    session.RequestStop();
    check(Refused(session.Press(WpdAgentPress::StartLive)) && Refused(session.Press(WpdAgentPress::StopLive)), "no press is allowed once the ending began");
    check(StateOf(session).presses[0].reason == kAgentReasonClosing, "and the reason says so");
    for (int i = 0; i < 5; ++i) session.Tick();
    session.StopAndClose();
    check(world.ended_workers == 2, "every worker had ended when StopAndClose returned");
    check(LogCount("live_session_finished closed=1") == 1, "the session was settled once");
    bool threw = false;
    try { session.StopAndClose(); } catch (const std::exception&) { threw = true; }
    check(!threw, "a second call has nothing to do");
    check(world.discover_calls == 1, "the ending looked for no bodies");
}

// A worker that does not end: the watchdog keeps running during the close budget.
void EndingGivesUp() {
    ResetWorld();
    world.mode = Mode::Stall;
    Session session(FakeBackend{}, std::chrono::milliseconds(300));
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live");
    session.RequestStop();
    const auto begin = Clock::now();
    bool threw = false;
    try { session.StopAndClose(); } catch (const std::exception&) { threw = true; }
    const auto waited = Clock::now() - begin;
    check(threw, "the ending reports workers that did not end");
    check(waited >= std::chrono::milliseconds(250) && waited < std::chrono::seconds(5), "after about the budget");
    check(world.cancel_calls > 0, "the watchdog was active during shutdown");
    bool threw_again = false;
    try { session.StopAndClose(); } catch (const std::exception&) { threw_again = true; }
    check(threw_again, "and keeps saying so");
    // Let the abandoned workers finish before the process goes on.
    world.release_stall = true;
    WaitForEnded(2);
    check(world.ended_workers == 2, "the abandoned workers ended once released");
}

void BlockedCancelKeepsShutdownUnconfirmed() {
    ResetWorld();
    Session session(FakeBackend{}, std::chrono::milliseconds(300));
    WpdCameraAgentDispatcher<Session> dispatcher(session, 1234, [] { return true; }, [](std::string_view) {});
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live");
    world.hold_cancel = true;
    auto tick = std::async(std::launch::async, [&] { dispatcher.Tick(); });
    check(WaitFor([&] { return world.cancel_entered.load(); }), "a watchdog call is held inside fake Cancel");
    auto shutdown = std::async(std::launch::async, [&] { return dispatcher.Shutdown(); });
    const bool ready = shutdown.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    check(ready, "shutdown returned within its budget while Cancel remained blocked");
    check(tick.wait_for(std::chrono::seconds(0)) == std::future_status::ready, "Cancel held neither the tick nor the host lock");
    check(world.ended_workers == 2 && !world.cancel_returned && world.cameras_gone == 0,
        "both camera workers stopped and their state was retained while cancellation was unconfirmed");
    // This also lets the previous synchronous implementation finish and report the failed checks.
    world.hold_cancel = false;
    check(!shutdown.get() && dispatcher.SessionFaulted(), "the host received the unsafe-close result and must retain the process lease");
    tick.get();
    check(WaitFor([&] { return world.cancel_returned.load(); }), "the abandoned fake cancellation was released");
}

// A stop press while the bodies are being looked for cancels the start: nothing is made.
void StopPressDuringStart() {
    ResetWorld();
    world.hold_discover = true;
    Session session;
    check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(WaitFor([&] { return world.discover_entered == 1; }), "the bodies are being looked for");
    check(!session.Press(WpdAgentPress::StopLive).has_value(), "StopLive is accepted while starting");
    check(CamerasAre(session, WpdAgentCameraState::Stopping, WpdAgentCameraState::Stopping) && !StartAllowed(session) && !StopAllowed(session),
        "both cameras say stopping; neither press is allowed until the start came back");
    check(Refused(session.Press(WpdAgentPress::StopLive)) && Refused(session.Press(WpdAgentPress::StartLive)), "and both are refused");
    world.hold_discover = false;
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session); }),
        "the cancelled start leaves the pair stopped");
    check(world.cameras_made == 0 && world.run_threads.empty() && world.discover_calls == 1, "no camera and no worker was made");
    check(LogCount("live_start_cancelled=1") == 1, "the cancel is logged once");
    session.RequestStop();
    session.StopAndClose();
}

// The bodies are looked for for longer than the ending can wait: the ending gives up on the start and says so, the session can be
// dropped, and the start that comes back later finds nothing to start and nothing to touch.
void EndingGivesUpOnAStartThatDoesNotComeBack() {
    ResetWorld();
    world.hold_discover = true;
    auto session = std::make_unique<Session>(FakeBackend{}, std::chrono::milliseconds(300));
    check(!session->Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
    check(WaitFor([&] { return world.discover_entered == 1; }), "the bodies are being looked for");
    session->RequestStop();
    check(Refused(session->Press(WpdAgentPress::StopLive)) && Refused(session->Press(WpdAgentPress::StartLive)), "no press once the ending began");
    const auto begin = Clock::now();
    bool threw = false;
    try { session->StopAndClose(); } catch (const std::exception&) { threw = true; }
    const auto waited = Clock::now() - begin;
    check(threw, "the ending reports that the start did not end");
    check(waited >= std::chrono::milliseconds(250) && waited < std::chrono::seconds(5), "after about the budget");
    check(world.cameras_made == 0 && world.run_threads.empty(), "nothing was made while the ending waited");
    bool threw_again = false;
    try { session->StopAndClose(); } catch (const std::exception&) { threw_again = true; }
    check(threw_again, "and keeps saying so while the start is away");
    // The session goes away while the starter is still looking. The starter holds the state it needs by itself.
    session.reset();
    world.hold_discover = false;
    check(WaitFor([&] { return world.discover_returned == 1; }), "the start came back after the session was gone");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    check(world.cameras_made == 0 && world.run_threads.empty() && world.cancel_calls == 0, "and it started nothing");
    check(LogCount("live_session_started") == 0 && LogCount("live_start_failed") == 0, "and it noted nothing as a start or a failure");
    check(world.discover_calls == 1, "the bodies were looked for once");
}

// The parent ends while the bodies are being looked for: the stop signal reaches the session at once, state is answered meanwhile, and the
// start that comes back later starts nothing.
void EndingIsNotHeldUpByAStart() {
    ResetWorld();
    world.hold_discover = true;
    Session session;
    std::atomic<bool> parent_gone{false};
    std::mutex dispatcher_log_mutex;
    std::vector<std::string> dispatcher_log;
    WpdCameraAgentDispatcher<Session> dispatcher(
        session, 1234, [&] { return !parent_gone; },
        [&](std::string_view line) {
            std::lock_guard lock(dispatcher_log_mutex);
            dispatcher_log.emplace_back(line);
        });
    const auto logged = [&](const char* needle) {
        std::lock_guard lock(dispatcher_log_mutex);
        return std::any_of(dispatcher_log.begin(), dispatcher_log.end(), [&](const std::string& line) { return line.find(needle) != std::string::npos; });
    };
    WpdAgentRequest start;
    start.request_id = "req-1";
    start.operation = WpdAgentOperation::Press;
    start.press = WpdAgentPress::StartLive;
    start.press_id = "55555555555555555555555555555555";
    const auto begin = Clock::now();
    const auto started = dispatcher.Handle(BuildWpdAgentRequest(start));
    check(ParseWpdAgentResponse(started).ok && Clock::now() - begin < std::chrono::seconds(1), "the press is answered while the bodies are being looked for");
    check(WaitFor([&] { return world.discover_entered == 1; }), "the bodies are being looked for");
    WpdAgentRequest state;
    state.request_id = "req-2";
    state.operation = WpdAgentOperation::State;
    const auto during = Clock::now();
    const auto state_answer = ParseWpdAgentResponse(dispatcher.Handle(BuildWpdAgentRequest(state)));
    check(state_answer.ok && state_answer.response.result_code == "AgentState" && Clock::now() - during < std::chrono::seconds(1),
        "state is answered meanwhile");
    // The parent ends: the tick begins the ending, which waits for the start to come back.
    parent_gone = true;
    std::atomic<bool> tick_returned{false};
    std::thread ending([&] {
        dispatcher.Tick();
        tick_returned = true;
    });
    check(WaitFor([&] { return logged("agent_shutdown=begin"); }, 2000), "the stop signal reached the session while the start was still under way");
    check(!tick_returned && world.discover_entered == 1, "the ending is still waiting for the start");
    state.request_id = "req-3";
    const auto closing_answer = ParseWpdAgentResponse(dispatcher.Handle(BuildWpdAgentRequest(state)));
    check(closing_answer.ok == false || closing_answer.response.result_code == "AgentFailure", "a request during the ending is answered by the codec alone");
    world.hold_discover = false;
    ending.join();
    check(tick_returned && dispatcher.ParentEnded() && !dispatcher.SessionFaulted(), "the ending finished once the start came back");
    check(world.cameras_made == 0 && world.run_threads.empty() && world.ended_workers == 0, "and the start that came back made nothing");
    check(LogCount("live_start_cancelled=1") == 1 && logged("agent_shutdown=closed"), "the cancel and the close are logged");
}

// The session behind the real dispatcher: a press id is taken once, a press that is not allowed is refused, and nothing that leaves carries
// a path or an identifier.
void BehindTheDispatcher() {
    ResetWorld();
    Session session;
    WpdCameraAgentDispatcher<Session> dispatcher(session, 1234, [] { return true; }, [](std::string_view) {});
    int sequence = 0;
    const auto ask = [&](WpdAgentRequest request) {
        request.request_id = "req-" + std::to_string(++sequence);
        return dispatcher.Handle(BuildWpdAgentRequest(request));
    };
    std::vector<std::string> answers;
    const auto code = [&](const std::string& answer) {
        answers.push_back(answer);
        const auto parsed = ParseWpdAgentResponse(answer);
        return parsed.ok ? parsed.response.result_code : std::string("unreadable");
    };
    WpdAgentRequest hello;
    hello.operation = WpdAgentOperation::Hello;
    WpdAgentRequest state;
    state.operation = WpdAgentOperation::State;
    WpdAgentRequest stop;
    stop.operation = WpdAgentOperation::Press;
    stop.press = WpdAgentPress::StopLive;
    stop.press_id = "11111111111111111111111111111111";
    WpdAgentRequest start;
    start.operation = WpdAgentOperation::Press;
    start.press = WpdAgentPress::StartLive;
    start.press_id = "22222222222222222222222222222222";
    WpdAgentRequest frame;
    frame.operation = WpdAgentOperation::Frame;
    frame.camera_alias = "CAM-A";

    check(code(ask(hello)) == "AgentHello" && code(ask(state)) == "AgentState", "hello and state are answered");
    check(world.discover_calls == 0 && world.cameras_made == 0, "hello and state open nothing");
    check(code(ask(frame)) == "LiveViewFrameUnavailable", "no frame before the Live runs");
    check(code(ask(stop)) == "PressNotAllowed", "StopLive while stopped: refused, whatever the application's button said");
    check(code(ask(stop)) == "PressAlreadySeen", "the same id again: refused as seen");
    check(code(ask(start)) == "PressAccepted", "StartLive is accepted");
    check(WaitFor([&] { return world.discover_calls == 1; }), "the bodies were looked for once");
    check(code(ask(start)) == "PressAlreadySeen" && world.discover_calls == 1, "the same id again starts nothing");
    start.press_id = "33333333333333333333333333333333";
    check(code(ask(start)) == "PressNotAllowed" && world.discover_calls == 1, "a new id while the Live runs is refused");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Live, WpdAgentCameraState::Live); }), "live");
    const auto frame_answer = ask(frame);
    check(code(frame_answer) == "LiveFrame", "a frame is answered");
    WpdAgentResponseExpectation expectation;
    expectation.operation = WpdAgentOperation::Frame;
    expectation.camera_alias = "CAM-A";
    const auto parsed_frame = ParseWpdAgentResponse(frame_answer, expectation);
    const auto* payload = parsed_frame.ok ? std::get_if<WpdAgentFramePayload>(&parsed_frame.response.payload) : nullptr;
    check(payload && payload->jpeg == world.jpeg, "the answer carries the decoded JPEG, read back by the application's strict reader");
    stop.press_id = "44444444444444444444444444444444";
    check(code(ask(stop)) == "PressAccepted", "StopLive is accepted while running");
    check(PumpUntil(session, [&] { return CamerasAre(session, WpdAgentCameraState::Stopped, WpdAgentCameraState::Stopped) && StartAllowed(session); }),
        "stopped");
    check(code(ask(state)) == "AgentState", "state after the end");
    // Nothing that leaves carries a path or an identifier (the application's reader refuses such a sentence as well).
    bool clean = true;
    for (const auto& answer : answers) {
        for (const char* needle : {":\\", "\\\\", "usb#", "vid_", "body-a", "body-b"})
            if (answer.find(needle) != std::string::npos) clean = false;
        std::size_t hex = 0;
        for (const char c : answer) {
            hex = (std::isxdigit(static_cast<unsigned char>(c)) != 0) ? hex + 1 : 0;
            if (hex >= 64) clean = false;
        }
    }
    check(clean, "no path, no identifier and no 64-digit hex run in any answer");
    dispatcher.Shutdown();
    check(world.ended_workers == 2, "the dispatcher's ending closed the session");
}
} // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    TypeShape();
    SentencesAreAllowedText();
    NothingStartsByItself();
    StartStopStart();
    FailureStaysUntilAcknowledged();
    DiscoverFailures();
    NotTwoRegistered();
    OneBodyFound();
    BothBodiesAsBefore();
    OnlyBodyFails();
    CloseNotConfirmed();
    EndingWaitsForTheWorkers();
    EndingGivesUp();
    StopPressDuringStart();
    EndingGivesUpOnAStartThatDoesNotComeBack();
    EndingIsNotHeldUpByAStart();
    BehindTheDispatcher();
    BlockedCancelKeepsShutdownUnconfirmed();
    std::cout << "wpd_camera_agent_session_tests: " << (checks - failures) << "/" << checks << " checks passed\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
