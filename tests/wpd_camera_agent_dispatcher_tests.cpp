// Tests of the WPD Camera Agent dispatcher, the pipe host entry and the ending
// sequence (wpd_camera_agent_dispatcher.hpp). The session is a fake that records
// every call; the pipe is a real in-process named pipe whose client is this test.
// No camera, no lease, no identity map and no file is touched.

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using namespace std::chrono_literals;

int g_failures = 0;

void Check(bool condition, const std::string& what) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << what << '\n';
    }
}

// ---------------------------------------------------------------------------
// The fake session
// ---------------------------------------------------------------------------

class FakeSession final {
public:
    // behaviour, set before the server starts
    std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    std::atomic<bool> throw_in_tick{false};
    bool throw_in_press{false};
    std::atomic<bool> throw_in_stop_and_close{false};
    std::atomic<bool> throw_in_request_stop{false};
    std::atomic<bool> block_stop_and_close{false};
    std::size_t frame_bytes{6};
    // Text the session hands to the dispatcher. The tests that use these call the
    // dispatcher directly, from one thread.
    std::string throw_message{"boom"};
    std::string failure_text;  // not empty: the first camera says failed with this text
    std::string press_reason;  // not empty: StartLive is not allowed, with this reason
    // A start that goes on after the press has returned (as the real session does it):
    // the press is accepted, a starter thread waits for release_start, and then
    // opens the camera unless the ending began meanwhile.
    std::atomic<bool> async_start{false};
    std::atomic<bool> release_start{false};
    std::atomic<int> start_cancelled{0};

    // observation
    std::atomic<int> active{0};
    std::atomic<int> max_active{0};
    std::atomic<bool> in_stop_and_close{false};
    std::atomic<bool> release_stop_and_close{false};

    std::vector<std::string> Calls() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return calls_;
    }
    int Count(std::string_view name) const {
        const auto calls = Calls();
        return static_cast<int>(std::count(calls.begin(), calls.end(), std::string(name)));
    }
    // Index of the first call with this name, or -1.
    int IndexOf(std::string_view name) const {
        const auto calls = Calls();
        const auto found = std::find(calls.begin(), calls.end(), std::string(name));
        return found == calls.end() ? -1 : static_cast<int>(found - calls.begin());
    }
    int OpenedCount() const { return opened_.load(); }
    // How many times the Stop of a running Live was sent (only the ending sends it).
    int StopsSent() const { return stops_sent_.load(); }
    ~FakeSession() {
        release_start = true;
        if (starter_.joinable()) starter_.join();
    }

    // ---- the session interface ----
    std::vector<std::string> RegisteredAliases() {
        Scope scope(*this, "RegisteredAliases");
        return aliases;
    }
    WpdAgentAnswer<WpdAgentStatePayload> State() {
        Scope scope(*this, "State");
        WpdAgentStatePayload state;
        for (const auto& alias : aliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = live_ ? WpdAgentCameraState::Live : WpdAgentCameraState::Stopped;
            if (starting_) camera.state = WpdAgentCameraState::Starting;
            camera.frame_count = live_ ? 3U : 0U;
            if (live_) camera.frame_age_ms = 20U;
            if (!failure_text.empty() && state.cameras.empty()) {
                camera.state = WpdAgentCameraState::Failed;
                camera.failure_text = failure_text;
            }
            state.cameras.push_back(camera);
        }
        WpdAgentPressStatus start{
            WpdAgentPress::StartLive, !live_ && !starting_, live_ ? "live is running" : (starting_ ? "live is starting" : "")};
        if (!press_reason.empty()) start = {WpdAgentPress::StartLive, false, press_reason};
        WpdAgentPressStatus stop{WpdAgentPress::StopLive, live_, live_ ? "" : "live is not running"};
        state.presses = {start, stop};
        return state;
    }
    std::optional<WpdAgentRejection> Press(WpdAgentPress press) {
        Scope scope(*this, press == WpdAgentPress::StartLive ? "PressStart" : "PressStop");
        if (throw_in_press) throw std::runtime_error(throw_message);
        if (press == WpdAgentPress::StartLive) {
            if (live_ || starting_) return WpdAgentRejection::PressNotAllowed;
            if (async_start) {
                starting_ = true;
                starter_ = std::thread([this] {
                    while (!release_start) std::this_thread::sleep_for(2ms);
                    if (closing_) {
                        ++start_cancelled;
                    } else {
                        live_ = true;
                        ++opened_;
                    }
                    starting_ = false;
                });
                return std::nullopt;
            }
            live_ = true;
            ++opened_;  // the only place where a camera would be opened
            return std::nullopt;
        }
        if (!live_) return WpdAgentRejection::PressNotAllowed;
        live_ = false;
        return std::nullopt;
    }
    WpdAgentAnswer<WpdAgentFramePayload> Frame(const std::string& alias) {
        Scope scope(*this, "Frame");
        if (!live_) return WpdAgentRejection::LiveViewFrameUnavailable;
        WpdAgentFramePayload frame;
        frame.camera_alias = alias;
        frame.frame_number = 3;
        frame.width = 16;
        frame.height = 16;
        frame.jpeg.assign(frame_bytes, 0x00);
        if (frame_bytes >= 4) {
            frame.jpeg[0] = 0xFF;
            frame.jpeg[1] = 0xD8;
            frame.jpeg[frame_bytes - 2] = 0xFF;
            frame.jpeg[frame_bytes - 1] = 0xD9;
        }
        return frame;
    }
    void Tick() {
        Scope scope(*this, "Tick");
        if (throw_in_tick) throw std::runtime_error("boom");
    }
    void RequestStop() {
        Scope scope(*this, "RequestStop");
        closing_ = true;
        if (throw_in_request_stop) throw std::runtime_error("boom");
    }
    void StopAndClose() {
        Scope scope(*this, "StopAndClose");
        in_stop_and_close = true;
        if (starter_.joinable()) starter_.join();  // waits for a start that is under way
        if (block_stop_and_close) {
            while (!release_stop_and_close) std::this_thread::sleep_for(5ms);
        }
        if (live_) {
            ++stops_sent_;
            live_ = false;
        }
        if (throw_in_stop_and_close) throw std::runtime_error("boom");
    }

private:
    struct Scope {
        Scope(FakeSession& owner, const char* name) : owner_(owner) {
            {
                std::lock_guard<std::mutex> lock(owner_.mutex_);
                owner_.calls_.emplace_back(name);
            }
            const int now = ++owner_.active;
            int seen = owner_.max_active.load();
            while (now > seen && !owner_.max_active.compare_exchange_weak(seen, now)) {
            }
        }
        ~Scope() { --owner_.active; }
        FakeSession& owner_;
    };

    mutable std::mutex mutex_;
    std::vector<std::string> calls_;
    std::atomic<bool> live_{false};
    std::atomic<bool> starting_{false};
    std::atomic<bool> closing_{false};
    std::atomic<int> opened_{0};
    std::atomic<int> stops_sent_{0};
    std::thread starter_;
};

static_assert(WpdAgentSessionType<FakeSession>);

// ---------------------------------------------------------------------------
// A real pipe client
// ---------------------------------------------------------------------------

std::string UniquePipeName(std::string_view label) {
    return "A0CameraStitcher.WpdAgent.DispatcherTest." + std::string(label) + "." +
           std::to_string(GetCurrentProcessId()) + "." +
           std::to_string(GetTickCount64());
}

HANDLE ConnectClient(const std::string& name, std::chrono::milliseconds timeout) {
    const std::wstring full = std::wstring(L"//./pipe/") + std::wstring(name.begin(), name.end());
    std::wstring path = full;
    std::replace(path.begin(), path.end(), L'/', wchar_t(92));
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const HANDLE pipe = CreateFileW(
            path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) return pipe;
        std::this_thread::sleep_for(10ms);
    }
    return INVALID_HANDLE_VALUE;
}

bool WriteAll(HANDLE pipe, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::size_t offset = 0;
    while (offset < size) {
        DWORD written = 0;
        if (!WriteFile(pipe, bytes + offset, static_cast<DWORD>(size - offset), &written, nullptr) ||
            written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

bool ReadAll(HANDLE pipe, void* data, std::size_t size) {
    auto* bytes = static_cast<unsigned char*>(data);
    std::size_t offset = 0;
    while (offset < size) {
        DWORD read = 0;
        if (!ReadFile(pipe, bytes + offset, static_cast<DWORD>(size - offset), &read, nullptr) ||
            read == 0) {
            return false;
        }
        offset += read;
    }
    return true;
}

bool SendFrame(HANDLE pipe, std::string_view body) {
    const std::uint32_t length = static_cast<std::uint32_t>(body.size());
    const unsigned char header[4] = {
        static_cast<unsigned char>(length & 0xFFU), static_cast<unsigned char>((length >> 8U) & 0xFFU),
        static_cast<unsigned char>((length >> 16U) & 0xFFU),
        static_cast<unsigned char>((length >> 24U) & 0xFFU)};
    return WriteAll(pipe, header, 4) && WriteAll(pipe, body.data(), body.size());
}

std::optional<std::string> ReadResponseAndAck(HANDLE pipe) {
    unsigned char header[4]{};
    if (!ReadAll(pipe, header, 4)) return std::nullopt;
    const std::uint32_t length = static_cast<std::uint32_t>(header[0]) |
                                 (static_cast<std::uint32_t>(header[1]) << 8U) |
                                 (static_cast<std::uint32_t>(header[2]) << 16U) |
                                 (static_cast<std::uint32_t>(header[3]) << 24U);
    if (length == 0 || length > 2U * 1024U * 1024U) return std::nullopt;
    std::string body(length, '\0');
    if (!ReadAll(pipe, body.data(), body.size())) return std::nullopt;
    const unsigned char ack = 0x06;
    if (!WriteAll(pipe, &ack, 1)) return std::nullopt;
    return body;
}

// One request on its own connection (the Agent serves one connection at a time).
std::optional<std::string> Exchange(const std::string& name, std::string_view request) {
    const HANDLE pipe = ConnectClient(name, 5000ms);
    if (pipe == INVALID_HANDLE_VALUE) return std::nullopt;
    std::optional<std::string> response;
    if (SendFrame(pipe, request)) response = ReadResponseAndAck(pipe);
    CloseHandle(pipe);
    return response;
}

std::string RequestId(int number) { return "t-" + std::to_string(number); }

std::string HelloRequest(int number) {
    return BuildWpdAgentRequest({RequestId(number), WpdAgentOperation::Hello, {}, {}, {}});
}
std::string StateRequest(int number) {
    return BuildWpdAgentRequest({RequestId(number), WpdAgentOperation::State, {}, {}, {}});
}
std::string FrameRequest(int number, const std::string& alias) {
    return BuildWpdAgentRequest({RequestId(number), WpdAgentOperation::Frame, {}, {}, alias});
}
std::string PressId(int number) {
    std::string id(32, '0');
    const std::string digits = std::to_string(number + 1000);
    id.replace(32 - digits.size(), digits.size(), digits);
    return id;
}
std::string PressRequest(int number, WpdAgentPress press, const std::string& press_id) {
    return BuildWpdAgentRequest(
        {RequestId(number), WpdAgentOperation::Press, press, press_id, {}});
}

// Reads the answer with the strict reader. Returns the result code, or an empty
// string when the answer is not a well-formed answer.
std::string ResultCodeOf(const std::string& response) {
    const auto parsed = ParseWpdAgentResponse(response);
    Check(parsed.ok, "the answer passes the strict reader: " + parsed.violation);
    return parsed.ok ? parsed.response.result_code : std::string();
}

// The needles of the path and identifier check, searched in the raw text of every answer.
void CheckNoPathOrIdentifier(const std::string& response, const std::string& what) {
    const char backslash = static_cast<char>(92);
    Check(response.find(std::string(":") + backslash) == std::string::npos, what + ": no drive path");
    Check(response.find(std::string(2, backslash)) == std::string::npos, what + ": no UNC or escaped backslash");
    Check(response.find("usb#") == std::string::npos && response.find("vid_") == std::string::npos,
          what + ": no device id");
    std::size_t run = 0;
    for (const char c : response) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        run = hex ? run + 1 : 0;
        // a press id is 32 hex characters and is echoed on purpose; 64 is a digest
        Check(run < 64, what + ": no 64 digit hex run");
        if (run >= 64) break;
    }
}

// ---------------------------------------------------------------------------
// A server on a thread
// ---------------------------------------------------------------------------

using Dispatcher = WpdCameraAgentDispatcher<FakeSession>;

struct Server {
    explicit Server(
        std::string_view label, std::uint32_t allowed_pid = GetCurrentProcessId(),
        std::chrono::milliseconds lifetime = 3000ms, bool public_entry = false)
        : name(UniquePipeName(label)),
          dispatcher(
              session, allowed_pid, [this] { return parent_alive.load(); },
              [this](std::string_view line) {
                  std::lock_guard<std::mutex> lock(log_mutex);
                  logs.emplace_back(line);
              }) {
        thread = std::thread([this, lifetime, public_entry] {
            try {
                result = public_entry
                             ? RunWpdCameraAgentNamedPipeServer(name, dispatcher)
                             : wpd_agent_serve_detail::ServeWithLifetime(name, dispatcher, lifetime);
            } catch (...) {
                threw = true;
            }
            finished = true;
        });
    }
    ~Server() {
        parent_alive = false;
        session.release_stop_and_close = true;
        session.release_start = true;
        if (thread.joinable()) thread.join();
    }
    bool WaitFinished(std::chrono::milliseconds timeout) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!finished && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(10ms);
        return finished;
    }
    void Join() {
        if (thread.joinable()) thread.join();
    }
    std::vector<std::string> Logs() {
        std::lock_guard<std::mutex> lock(log_mutex);
        return logs;
    }

    std::string name;
    FakeSession session;
    std::atomic<bool> parent_alive{true};
    std::mutex log_mutex;
    std::vector<std::string> logs;
    Dispatcher dispatcher;
    std::thread thread;
    WpdAgentServeResult result;
    std::atomic<bool> threw{false};
    std::atomic<bool> finished{false};
};

bool WaitUntil(const std::function<bool()>& condition, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!condition() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(5ms);
    return condition();
}

// The dispatcher of the first stage with the lost-answer hook added. The pipe loop asks the hook only when the dispatcher has it, so a
// wrapper that forwards everything else lets the loop and the ending sequence run as they do for the dispatcher itself. The hook says
// yes for the first kTolerated lost answers in a row (the rule of the v3 dispatcher for reads) and remembers every number it was asked.
class LostAnswerHookDispatcher final {
public:
    static constexpr unsigned kTolerated = 4;

    explicit LostAnswerHookDispatcher(Dispatcher& inner) : inner_(inner) {}

    [[nodiscard]] std::string Handle(std::string_view request) noexcept { return inner_.Handle(request); }
    void OnIdle() noexcept { inner_.OnIdle(); }
    [[nodiscard]] bool ShouldStop() const noexcept { return inner_.ShouldStop(); }
    [[nodiscard]] bool PeerAllowed(std::uint32_t process_id) const noexcept { return inner_.PeerAllowed(process_id); }
    void PeerRefused() noexcept { inner_.PeerRefused(); }
    void Tick() noexcept { inner_.Tick(); }
    bool Shutdown() noexcept { return inner_.Shutdown(); }
    [[nodiscard]] bool ParentEnded() const noexcept { return inner_.ParentEnded(); }
    [[nodiscard]] bool SessionFaulted() const noexcept { return inner_.SessionFaulted(); }

    [[nodiscard]] bool KeepServingAfterLostAnswer(unsigned lost_in_a_row) noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        asked_.push_back(lost_in_a_row);
        return lost_in_a_row <= kTolerated;
    }
    std::vector<unsigned> Asked() {
        std::lock_guard<std::mutex> lock(mutex_);
        return asked_;
    }

private:
    Dispatcher& inner_;
    std::mutex mutex_;
    std::vector<unsigned> asked_;
};

// A server whose loop is fed through the lost-answer hook. The session and the first-stage dispatcher are the ones of Server.
struct HookedServer {
    explicit HookedServer(std::string_view label, std::chrono::milliseconds lifetime = 60000ms)
        : name(UniquePipeName(label)),
          dispatcher(session, GetCurrentProcessId(), [this] { return parent_alive.load(); }, {}),
          hooked(dispatcher) {
        thread = std::thread([this, lifetime] {
            try {
                result = wpd_agent_serve_detail::ServeWithLifetime(name, hooked, lifetime);
            } catch (...) {
                threw = true;
            }
            finished = true;
        });
    }
    ~HookedServer() {
        parent_alive = false;
        session.release_stop_and_close = true;
        session.release_start = true;
        if (thread.joinable()) thread.join();
    }
    bool WaitFinished(std::chrono::milliseconds timeout) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!finished && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(10ms);
        return finished;
    }
    void Join() {
        if (thread.joinable()) thread.join();
    }

    std::string name;
    FakeSession session;
    std::atomic<bool> parent_alive{true};
    Dispatcher dispatcher;
    LostAnswerHookDispatcher hooked;
    std::thread thread;
    WpdAgentServeResult result;
    std::atomic<bool> threw{false};
    std::atomic<bool> finished{false};
};

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

// Nothing starts by itself: only a press that passed the form check reaches
// the only call that may open a camera.
void TestNothingStartsByItself() {
    Server server("idle");
    std::this_thread::sleep_for(400ms);  // several ticks
    Check(server.session.OpenedCount() == 0, "idle: nothing opened by running");
    Check(server.session.Count("PressStart") == 0 && server.session.Count("PressStop") == 0,
          "idle: no press reached the session");
    Check(server.session.Count("Tick") >= 3, "idle: the tick runs");

    // hello, state and frame never open anything
    const auto hello = Exchange(server.name, HelloRequest(1));
    Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "hello answers");
    const auto state = Exchange(server.name, StateRequest(2));
    Check(state.has_value() && ResultCodeOf(*state) == "AgentState", "state answers");
    const auto frame = Exchange(server.name, FrameRequest(3, "CAM-A"));
    Check(frame.has_value() && ResultCodeOf(*frame) == "LiveViewFrameUnavailable",
          "frame before the live starts is unavailable");
    Check(server.session.OpenedCount() == 0, "hello, state and frame open nothing");
    Check(server.session.Count("PressStart") == 0, "hello, state and frame make no press");

    // a malformed or unknown request never reaches the press call
    const auto bad = Exchange(server.name, "{\"not\":\"a request\"}");
    Check(bad.has_value() && ResultCodeOf(*bad) != "PressAccepted", "a malformed request is refused");
    const auto unknown_press = Exchange(
        server.name,
        std::string(R"({"schemaVersion":"a0.camera-agent.wpd-dual.v1","simulation":false,"marker":"WpdDual",)") +
            R"("requestId":"t-9","operation":"press","payload":{"press":"Capture","pressId":")" +
            PressId(9) + "\"}}");
    Check(unknown_press.has_value() && ResultCodeOf(*unknown_press) == "UnknownPress",
          "an unknown press is refused");
    Check(server.session.OpenedCount() == 0 && server.session.Count("PressStart") == 0,
          "refused requests open nothing");

    for (const auto* text : {&*hello, &*state, &*frame, &*bad, &*unknown_press}) {
        CheckNoPathOrIdentifier(*text, "idle answers");
    }
}

void TestPressJudgedByTheSessionAndIdsRemembered() {
    Server server("press");
    // a press the session refuses: the id is remembered all the same
    const auto stop_first = Exchange(server.name, PressRequest(1, WpdAgentPress::StopLive, PressId(1)));
    Check(stop_first.has_value() && ResultCodeOf(*stop_first) == "PressNotAllowed",
          "a stop while stopped is refused by the session");
    const auto stop_again = Exchange(server.name, PressRequest(2, WpdAgentPress::StopLive, PressId(1)));
    Check(stop_again.has_value() && ResultCodeOf(*stop_again) == "PressAlreadySeen",
          "a refused press id is not usable a second time");
    Check(server.session.Count("PressStop") == 1, "the second use did not reach the session");

    const auto start = Exchange(server.name, PressRequest(3, WpdAgentPress::StartLive, PressId(2)));
    Check(start.has_value() && ResultCodeOf(*start) == "PressAccepted", "a start is accepted");
    Check(server.session.OpenedCount() == 1, "the start reached the session once");
    const auto start_reuse = Exchange(server.name, PressRequest(4, WpdAgentPress::StartLive, PressId(2)));
    Check(start_reuse.has_value() && ResultCodeOf(*start_reuse) == "PressAlreadySeen",
          "the same press id again is refused");
    Check(server.session.OpenedCount() == 1, "no second open");

    const auto state = Exchange(server.name, StateRequest(5));
    Check(state.has_value() && ResultCodeOf(*state) == "AgentState", "state while live");
    const auto frame = Exchange(server.name, FrameRequest(6, "CAM-A"));
    Check(frame.has_value() && ResultCodeOf(*frame) == "LiveFrame", "frame while live");
    const auto other = Exchange(server.name, FrameRequest(7, "CAM-Z"));
    Check(other.has_value() && ResultCodeOf(*other) == "UnknownCameraAlias", "an unregistered alias is refused");
    Check(server.session.IndexOf("Frame") >= 0 && server.session.Count("Frame") == 1,
          "the unregistered alias never reached the session");
    for (const auto* text : {&*stop_first, &*stop_again, &*start, &*start_reuse, &*state, &*frame, &*other}) {
        CheckNoPathOrIdentifier(*text, "press answers");
    }
    Check(server.session.max_active == 1, "session calls never overlapped");
}

void TestDirectHandleEdges() {
    FakeSession session;
    std::atomic<bool> alive{true};
    Dispatcher dispatcher(session, GetCurrentProcessId(), [&alive] { return alive.load(); }, {});

    // never empty, whatever arrives
    for (const std::string text : {std::string(), std::string("{"), std::string(70000, 'x'), std::string("[]")}) {
        const std::string answer = dispatcher.Handle(text);
        Check(!answer.empty(), "an answer exists for any input");
        Check(!ResultCodeOf(answer).empty(), "the answer for any input is a well-formed refusal");
    }
    Check(ResultCodeOf(dispatcher.Handle(std::string(70000, 'x'))) == "RequestTooLarge", "too large");

    // an exception in the session becomes AgentFailure that echoes the request id
    session.throw_in_press = true;
    const std::string failed = dispatcher.Handle(PressRequest(1, WpdAgentPress::StartLive, PressId(1)));
    const auto parsed = ParseWpdAgentResponse(failed);
    Check(parsed.ok && parsed.response.result_code == "AgentFailure" && parsed.response.request_id == RequestId(1),
          "a throwing session gives AgentFailure with the request id");
    Check(failed.find("boom") == std::string::npos, "the exception text is not sent");
    session.throw_in_press = false;

    // a frame over the limit is refused, not truncated
    session.frame_bytes = kWpdAgentMaxFrameBytes + 1;
    Check(ResultCodeOf(dispatcher.Handle(PressRequest(2, WpdAgentPress::StartLive, PressId(2)))) == "PressAccepted",
          "start for the frame test");
    Check(ResultCodeOf(dispatcher.Handle(FrameRequest(3, "CAM-A"))) == "LiveViewFrameTooLarge",
          "a frame over the limit is refused");
    session.frame_bytes = 2;  // not a frame at all: the builder refuses it
    Check(ResultCodeOf(dispatcher.Handle(FrameRequest(4, "CAM-A"))) == "AgentFailure",
          "a frame that is not a JPEG is not sent");

    // the id table has a limit
    for (std::size_t index = 0; index < kWpdAgentPressLedgerCapacity; ++index) {
        std::string id(32, 'a');
        const std::string number = std::to_string(index + 100000);
        id.replace(32 - number.size(), number.size(), number);
        (void)dispatcher.Handle(PressRequest(5, WpdAgentPress::StopLive, id));
    }
    Check(ResultCodeOf(dispatcher.Handle(PressRequest(6, WpdAgentPress::StopLive, PressId(77)))) == "PressIdTableFull",
          "a full id table refuses new ids");

    // peers
    Check(dispatcher.PeerAllowed(GetCurrentProcessId()), "the parent is allowed");
    Check(!dispatcher.PeerAllowed(GetCurrentProcessId() + 4), "another process is not allowed");
    FakeSession other_session;
    Dispatcher no_parent(other_session, 0, [] { return true; }, {});
    Check(!no_parent.PeerAllowed(0) && !no_parent.PeerAllowed(4), "a dispatcher without a parent id allows nobody");
}

void TestEndingOrderAndIdempotence() {
    FakeSession session;
    Dispatcher dispatcher(session, GetCurrentProcessId(), [] { return true; }, {});
    Check(dispatcher.Shutdown(), "shutdown reports a clean close");
    Check(dispatcher.Shutdown(), "a second shutdown reports the same");
    Check(session.Count("RequestStop") == 1 && session.Count("StopAndClose") == 1, "each end call ran once");
    Check(session.IndexOf("RequestStop") < session.IndexOf("StopAndClose"), "the stop request comes first");

    const std::string after = dispatcher.Handle(PressRequest(1, WpdAgentPress::StartLive, PressId(1)));
    const auto parsed = ParseWpdAgentResponse(after);
    Check(parsed.ok && parsed.response.result_code == "AgentFailure", "a request after the end is refused");
    Check(session.OpenedCount() == 0 && session.Count("PressStart") == 0, "and never reaches the session");
    dispatcher.Tick();
    Check(session.Count("Tick") == 0, "no tick reaches the session after the end");

    // two callers at once: the second waits for the first
    FakeSession slow;
    slow.block_stop_and_close = true;
    Dispatcher slow_dispatcher(slow, GetCurrentProcessId(), [] { return true; }, {});
    std::atomic<bool> second_returned{false};
    std::thread first([&] { (void)slow_dispatcher.Shutdown(); });
    Check(WaitUntil([&] { return slow.in_stop_and_close.load(); }, 2000ms), "the first shutdown is closing");
    std::thread second([&] {
        (void)slow_dispatcher.Shutdown();
        second_returned = true;
    });
    std::this_thread::sleep_for(150ms);
    Check(!second_returned, "the second caller waits while the first is still closing");
    slow.release_stop_and_close = true;
    first.join();
    second.join();
    Check(second_returned && slow.Count("StopAndClose") == 1, "the second caller returned after the first, no second close");
}

void TestConcurrentCallsAreSerialised() {
    Server server("serial");
    std::vector<std::thread> clients;
    for (int index = 0; index < 4; ++index) {
        clients.emplace_back([&server, index] {
            for (int round = 0; round < 10; ++round) {
                (void)server.dispatcher.Handle(StateRequest(index * 100 + round));
                (void)server.dispatcher.Handle(HelloRequest(index * 100 + round));
            }
        });
    }
    for (auto& client : clients) client.join();
    Check(server.session.max_active == 1, "calls from several threads and the tick never overlap in the session");
}

// The tick thread notices the end of the parent and closes the session right
// away (before the pipe loop gets to its next idle check). Uses the public entry
// with its real lifetime: the entry returns after the loop's next idle check.
void TestParentEndedClosesSession() {
    Server server("parent", GetCurrentProcessId(), 3000ms, true);
    const auto hello = Exchange(server.name, HelloRequest(1));
    Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "serving before the parent ends");
    server.parent_alive = false;
    Check(WaitUntil([&] { return server.session.Count("StopAndClose") == 1; }, 1500ms),
          "the session is closed within a second and a half of the parent ending");
    Check(server.WaitFinished(8000ms), "the entry returns after the parent ended");
    server.Join();
    Check(!server.threw, "the entry did not throw");
    Check(server.result.end == WpdAgentServeEnd::ParentEnded, "the end is reported as the parent ending");
    Check(server.result.session_closed, "the session is reported closed");
    const auto calls = server.session.Calls();
    Check(server.session.Count("RequestStop") == 1 && server.session.Count("StopAndClose") == 1,
          "stop request and close, once each");
    Check(server.session.IndexOf("RequestStop") < server.session.IndexOf("StopAndClose"), "stop request before close");
    Check(!calls.empty() && calls.back() == "StopAndClose", "nothing reaches the session after the close");
    Check(server.session.OpenedCount() == 0, "the end opened nothing");
    const auto logs = server.Logs();
    Check(std::count(logs.begin(), logs.end(), std::string("agent_shutdown=closed")) == 1, "one closed line");
}

// A request that arrives while the session is closing is refused without
// touching the session. The client is already connected (the server is waiting for
// its request) when the parent ends, so the loop is certain to serve it.
void TestRequestDuringClosing() {
    Server server("closing");
    server.session.block_stop_and_close = true;
    const HANDLE pipe = ConnectClient(server.name, 5000ms);
    Check(pipe != INVALID_HANDLE_VALUE, "connect before the parent ends");
    server.parent_alive = false;
    Check(WaitUntil([&] { return server.session.in_stop_and_close.load(); }, 1500ms), "the close has begun");
    const int calls_before = static_cast<int>(server.session.Calls().size());
    std::optional<std::string> answer;
    if (pipe != INVALID_HANDLE_VALUE) {
        if (SendFrame(pipe, PressRequest(1, WpdAgentPress::StartLive, PressId(1)))) answer = ReadResponseAndAck(pipe);
        CloseHandle(pipe);
    }
    Check(answer.has_value(), "the pipe still answers while closing");
    if (answer) {
        const auto parsed = ParseWpdAgentResponse(*answer);
        Check(parsed.ok && parsed.response.result_code == "AgentFailure" && parsed.response.request_id == RequestId(1),
              "the answer is AgentFailure with the request id");
    }
    Check(static_cast<int>(server.session.Calls().size()) == calls_before, "the session was not called while closing");
    Check(server.session.OpenedCount() == 0, "no press reached the session while closing");
    server.session.release_stop_and_close = true;
    Check(server.WaitFinished(8000ms), "the entry returns once the close is done");
    server.Join();
    Check(server.result.session_closed, "closed");
}

// Waits until the first bytes of the answer are in the pipe, without reading them. A client that closes before the Agent has taken its
// connection is never seen by the Agent (ConnectNamedPipe answers ERROR_NO_DATA), and one that closes before its request was read is not a
// lost answer; once the answer is there, the Agent has dispatched the request and is waiting for the acknowledgment.
bool AnswerIsWaiting(HANDLE pipe, std::chrono::milliseconds timeout) {
    return WaitUntil(
        [&] {
            DWORD available = 0;
            return PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) != FALSE && available >= 4U;
        },
        timeout);
}

// The pipe is cut after a request was dispatched: the entry ends, closing first.
void TestPipeCutAfterDispatch() {
    Server server("cut");
    const HANDLE pipe = ConnectClient(server.name, 5000ms);
    Check(pipe != INVALID_HANDLE_VALUE, "connect");
    if (pipe != INVALID_HANDLE_VALUE) {
        (void)SendFrame(pipe, HelloRequest(1));
        Check(AnswerIsWaiting(pipe, 3000ms), "the answer was written before the cut");
        CloseHandle(pipe);  // never reads the answer, never sends the acknowledgment
    }
    Check(server.WaitFinished(6000ms), "the entry ends when an answer could not be delivered");
    server.Join();
    Check(server.result.end == WpdAgentServeEnd::PipeCut, "reported as a cut pipe");
    Check(server.result.session_closed, "closed before returning");
    Check(server.session.Count("StopAndClose") == 1, "closed once");
    Check(server.session.OpenedCount() == 0, "nothing opened");
}

// A client sends a Hello and goes away without reading the answer or acknowledging it: the answer was written and not taken.
void CutAfterHello(const std::string& name, int number) {
    const HANDLE pipe = ConnectClient(name, 5000ms);
    Check(pipe != INVALID_HANDLE_VALUE, "connect for a cut");
    if (pipe == INVALID_HANDLE_VALUE) return;
    (void)SendFrame(pipe, HelloRequest(number));
    Check(AnswerIsWaiting(pipe, 3000ms), "the answer was written before the cut");
    CloseHandle(pipe);
}

// With the hook, answers that were not taken do not end the Agent until the fifth in a row, and an answer that was taken starts the count
// again. The hook is asked with the number of lost answers in a row: 1, 2, 3, 4, then 1 again after an answer that was taken.
void TestLostReadAnswersKeepServingWithTheHook() {
    HookedServer server("lostreads");
    for (int round = 0; round < 2; ++round) {
        const std::size_t before = server.hooked.Asked().size();
        for (unsigned cut = 1; cut <= LostAnswerHookDispatcher::kTolerated; ++cut) {
            CutAfterHello(server.name, static_cast<int>(round * 10U + cut));
            Check(WaitUntil([&] { return server.hooked.Asked().size() == before + cut; }, 6000ms), "the hook was asked after a cut");
        }
        const auto asked = server.hooked.Asked();
        const std::vector<unsigned> expected{1U, 2U, 3U, 4U};
        Check(asked.size() == before + 4U && std::equal(expected.begin(), expected.end(), asked.begin() + static_cast<std::ptrdiff_t>(before)),
              "the hook is asked 1, 2, 3, 4 (round " + std::to_string(round) + ")");
        const auto hello = Exchange(server.name, HelloRequest(100 + round));
        Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "the Agent still answers after four lost answers in a row");
        Check(!server.finished, "the server is still running after four lost answers");
    }
    Check(server.session.Count("StopAndClose") == 0, "the session was not closed");
}

// The fifth lost answer in a row ends the Agent as before: reported as a cut pipe, closed once before returning.
void TestFifthLostAnswerInARowEnds() {
    HookedServer server("fifthlost");
    for (int cut = 1; cut <= 5; ++cut) {
        CutAfterHello(server.name, cut);
        if (cut < 5) {
            Check(WaitUntil([&] { return server.hooked.Asked().size() == static_cast<std::size_t>(cut); }, 6000ms),
                  "the hook was asked after a cut");
            Check(!server.finished, "the Agent goes on before the fifth lost answer");
        }
    }
    Check(server.WaitFinished(8000ms), "the Agent ends at the fifth lost answer in a row");
    server.Join();
    const std::vector<unsigned> expected{1U, 2U, 3U, 4U, 5U};
    Check(server.hooked.Asked() == expected, "the hook was asked 1 to 5");
    Check(server.result.end == WpdAgentServeEnd::PipeCut, "reported as a cut pipe");
    Check(server.result.session_closed && server.session.Count("StopAndClose") == 1, "closed once before returning");
}

// A client that goes away before sending a whole request does not end the Agent.
void TestPipeCutBeforeDispatchKeepsServing() {
    Server server("shortcut");
    {
        const HANDLE pipe = ConnectClient(server.name, 5000ms);
        Check(pipe != INVALID_HANDLE_VALUE, "connect");
        if (pipe != INVALID_HANDLE_VALUE) {
            const unsigned char partial[2] = {0x10, 0x00};
            (void)WriteAll(pipe, partial, 2);
            CloseHandle(pipe);
        }
    }
    const auto hello = Exchange(server.name, HelloRequest(1));
    Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "still serving after a half request");
    Check(server.session.Count("StopAndClose") == 0, "the session was not closed");
    Check(!server.finished, "the server is still running");
}

// A peer that is not the parent is dropped, counted, logged once, and the
// Agent keeps serving.
void TestUnknownPeerIsDroppedAndServingContinues() {
    Server server("peer", GetCurrentProcessId() + 4);  // nobody here is that process
    for (int index = 0; index < 3; ++index) {
        const HANDLE pipe = ConnectClient(server.name, 5000ms);
        Check(pipe != INVALID_HANDLE_VALUE, "connect");
        if (pipe == INVALID_HANDLE_VALUE) continue;
        (void)SendFrame(pipe, HelloRequest(index));
        unsigned char byte = 0;
        DWORD read = 0;
        const BOOL ok = ReadFile(pipe, &byte, 1, &read, nullptr);
        Check(!(ok && read > 0), "a refused peer gets no answer");
        CloseHandle(pipe);
    }
    Check(WaitUntil([&] { return server.dispatcher.PeerRefusedCount() == 3U; }, 3000ms), "three refusals counted");
    Check(!server.finished, "the Agent kept serving after the unknown peers");
    Check(server.session.Count("RegisteredAliases") == 0 && server.session.Count("State") == 0 &&
              server.session.Count("PressStart") == 0 && server.session.Count("Frame") == 0,
          "an unknown peer never reaches the session");
    Check(server.session.Count("StopAndClose") == 0, "an unknown peer does not close the session");
    const auto logs = server.Logs();
    Check(std::count(logs.begin(), logs.end(), std::string("agent_peer_refused=1")) == 1, "the first refusal is logged");
    Check(std::count(logs.begin(), logs.end(), std::string("agent_peer_refused=2")) == 0 &&
              std::count(logs.begin(), logs.end(), std::string("agent_peer_refused=3")) == 0,
          "a flood is not logged line by line");
    // still accepting: a fourth peer is dropped as well. Like the first three it stays connected until the Agent drops it: a client that
    // closes before the Agent has taken its connection (ConnectNamedPipe then answers ERROR_NO_DATA) is a peer the Agent never saw, and
    // is not counted.
    const HANDLE fourth = ConnectClient(server.name, 5000ms);
    Check(fourth != INVALID_HANDLE_VALUE, "a fourth connection is accepted");
    if (fourth != INVALID_HANDLE_VALUE) {
        unsigned char byte = 0;
        DWORD read = 0;
        const BOOL ok = ReadFile(fourth, &byte, 1, &read, nullptr);
        Check(!(ok && read > 0), "the fourth refused peer gets no answer");
        CloseHandle(fourth);
    }
    Check(WaitUntil([&] { return server.dispatcher.PeerRefusedCount() == 4U; }, 3000ms), "four refusals counted");
    // A fifth peer connects and goes away at once. The Agent may or may not have taken its connection before it was closed (see above), so
    // it is counted or it is not: the count is not held to one number here.
    {
        const HANDLE fifth = ConnectClient(server.name, 5000ms);
        Check(fifth != INVALID_HANDLE_VALUE, "a fifth connection is accepted");
        if (fifth != INVALID_HANDLE_VALUE) CloseHandle(fifth);
    }
    // A sixth peer waits like the fourth and is dropped with no answer: the Agent went on accepting after the peer that left at once.
    const HANDLE sixth = ConnectClient(server.name, 5000ms);
    Check(sixth != INVALID_HANDLE_VALUE, "a sixth connection is accepted");
    if (sixth != INVALID_HANDLE_VALUE) {
        unsigned char byte = 0;
        DWORD read = 0;
        const BOOL ok = ReadFile(sixth, &byte, 1, &read, nullptr);
        Check(!(ok && read > 0), "the sixth refused peer gets no answer");
        CloseHandle(sixth);
    }
    Check(WaitUntil([&] {
        const auto refused = server.dispatcher.PeerRefusedCount();
        return refused == 5U || refused == 6U;
    }, 3000ms), "five or six refusals counted after a peer that left at once");
    Check(!server.finished, "the Agent kept serving after a peer that left at once");
    Check(server.session.Count("StopAndClose") == 0, "a peer that left at once does not close the session");
}

void TestLifetimeEnd() {
    Server server("lifetime", GetCurrentProcessId(), 800ms);
    Check(server.WaitFinished(6000ms), "the loop ends at the end of its budget");
    server.Join();
    Check(!server.threw && server.result.end == WpdAgentServeEnd::LifetimeEnded, "reported as the lifetime ending");
    Check(server.result.session_closed && server.session.Count("StopAndClose") == 1, "closed before returning");
}

void TestSessionFaults() {
    {
        Server server("tickfault", GetCurrentProcessId(), 1500ms);
        server.session.throw_in_tick = true;
        Check(server.WaitFinished(6000ms), "a throwing tick ends the entry");
        server.Join();
        Check(server.result.end == WpdAgentServeEnd::SessionFaulted, "reported as a session fault");
        Check(server.result.session_closed && server.session.Count("StopAndClose") == 1, "and the session is closed");
    }
    {
        Server server("closefault", GetCurrentProcessId(), 1500ms);
        server.session.throw_in_stop_and_close = true;
        server.parent_alive = false;
        Check(server.WaitFinished(6000ms), "an end that throws still returns");
        server.Join();
        Check(!server.result.session_closed, "and says the session was not closed cleanly");
        Check(server.result.end == WpdAgentServeEnd::SessionFaulted, "reported as a session fault");
    }
}

// The loop itself fails (the pipe name is refused): the session is still stopped and
// closed before the failure leaves the entry.
void TestLoopFailureStillCloses() {
    FakeSession session;
    Dispatcher dispatcher(session, GetCurrentProcessId(), [] { return true; }, {});
    bool threw = false;
    try {
        (void)wpd_agent_serve_detail::ServeWithLifetime("not a safe name", dispatcher, 1000ms);
    } catch (...) {
        threw = true;
    }
    Check(threw, "a refused pipe name is thrown out of the entry");
    Check(session.Count("RequestStop") == 1 && session.Count("StopAndClose") == 1, "but the session was closed first");
    Check(session.OpenedCount() == 0, "nothing opened");
}

// ---------------------------------------------------------------------------
// Behaviour contracts: nothing starts by itself, presses, needles, unknown
// peers, the end of the parent
// ---------------------------------------------------------------------------

// A dispatcher over a fake session, called from this thread only (no pipe, no tick).
struct Direct {
    Direct()
        : dispatcher(
              session, GetCurrentProcessId(), [this] { return alive.load(); },
              [this](std::string_view line) {
                  std::lock_guard<std::mutex> lock(log_mutex);
                  logs.emplace_back(line);
              }) {}
    std::string Ask(const std::string& request) { return dispatcher.Handle(request); }
    std::string Code(const std::string& request) { return ResultCodeOf(Ask(request)); }
    std::vector<std::string> Logs() {
        std::lock_guard<std::mutex> lock(log_mutex);
        return logs;
    }

    FakeSession session;
    std::atomic<bool> alive{true};
    std::mutex log_mutex;
    std::vector<std::string> logs;
    Dispatcher dispatcher;
};

// 32 lower case hex characters, never all zero, one per number.
std::string HexId(unsigned number) {
    static const char digits[] = "0123456789abcdef";
    std::string id(32, '0');
    unsigned value = number + 1U;
    for (int position = 31; position >= 24 && value != 0; --position) {
        id[static_cast<std::size_t>(position)] = digits[value & 0xFU];
        value >>= 4U;
    }
    return id;
}

std::string Envelope(std::string_view request_id, std::string_view operation, std::string_view payload) {
    return std::string(R"({"schemaVersion":"a0.camera-agent.wpd-dual.v1","simulation":false,"marker":"WpdDual",)") +
           R"("requestId":")" + std::string(request_id) + R"(","operation":")" + std::string(operation) +
           R"(","payload":)" + std::string(payload) + "}";
}
std::string PressEnvelope(std::string_view payload) { return Envelope("p-1", "press", payload); }
std::string StartRequest(unsigned id_number) { return PressRequest(1, WpdAgentPress::StartLive, HexId(id_number)); }
std::string StopRequest(unsigned id_number) { return PressRequest(2, WpdAgentPress::StopLive, HexId(id_number)); }

bool IsKnownLogLine(const std::string& line) {
    static const std::set<std::string> fixed{
        "agent_shutdown=begin", "agent_shutdown=closed", "agent_shutdown=failed", "agent_session_fault=tick"};
    if (fixed.count(line) != 0) return true;
    const std::string prefix = "agent_peer_refused=";
    if (line.rfind(prefix, 0) != 0 || line.size() == prefix.size()) return false;
    return std::all_of(line.begin() + static_cast<std::ptrdiff_t>(prefix.size()), line.end(),
                       [](char c) { return c >= '0' && c <= '9'; });
}

void CheckLogLinesAreFixed(const std::vector<std::string>& logs, const std::string& what) {
    for (const auto& line : logs) {
        Check(IsKnownLogLine(line), what + ": a log line is one of the fixed lines");
        CheckNoPathOrIdentifier(line, what + " log line");
    }
}

// Fake values that look like what must not leave. They are made at run time from
// pieces; "needle" is the marker that no answer may contain.
void CheckNoNeedle(const std::string& answer, const std::string& what) {
    std::string lower = answer;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    Check(lower.find("needle") == std::string::npos, what + ": nothing of the fake value is in the answer");
    CheckNoPathOrIdentifier(answer, what);
}

std::vector<std::pair<std::string, std::string>> NeedleTexts() {
    const std::string back(1, static_cast<char>(92));
    return {
        {"drive path", "C:" + back + "Users" + back + "needleuser" + back + "x"},
        {"UNC path", back + back + "needle-host" + back + "share"},
        {"extended device path", back + back + "?" + back + "usb#vid_0000&pid_0000#needledev"},
        {"device id", "usb#vid_0000&pid_0000#needledev"},
        {"64 digit digest", std::string(64, 'a')},
        {"PC name", "DESKTOP-NEEDLE1"},
        {"drive path with slashes", "C:/Users/needleuser/x"},
        {"user folder", "/Users/needleuser/x"},
        {"UNC path with slashes", "//needle-host/share/x"},
    };
}

// hello, state and frame are asked again and again, with bad requests mixed in:
// the session is never asked to press, to stop or to end, and nothing is opened.
void TestRepeatedIdleTrafficOpensNothing() {
    Server server("repeat", GetCurrentProcessId(), 60000ms);
    int number = 0;
    for (int round = 0; round < 25; ++round) {
        const auto hello = Exchange(server.name, HelloRequest(++number));
        Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "hello every round");
        const auto state = Exchange(server.name, StateRequest(++number));
        Check(state.has_value() && ResultCodeOf(*state) == "AgentState", "state every round");
        const auto frame = Exchange(server.name, FrameRequest(++number, round % 2 == 0 ? "CAM-A" : "CAM-B"));
        Check(frame.has_value() && ResultCodeOf(*frame) == "LiveViewFrameUnavailable", "no frame every round");
        if (round % 5 == 0) {
            const auto bad = Exchange(server.name, "{\"not\":\"a request\"}");
            Check(bad.has_value() && ResultCodeOf(*bad) == "UnexpectedField", "a bad request is refused");
            const auto unknown = Exchange(server.name, FrameRequest(++number, "CAM-Z"));
            Check(unknown.has_value() && ResultCodeOf(*unknown) == "UnknownCameraAlias", "an unregistered alias is refused");
        }
    }
    std::this_thread::sleep_for(300ms);  // several ticks
    const auto calls = server.session.Calls();
    const std::set<std::string> allowed{"RegisteredAliases", "State", "Frame", "Tick"};
    int outside = 0;
    for (const auto& name : calls) {
        if (allowed.count(name) == 0) ++outside;
    }
    Check(outside == 0, "the only calls are the reading calls and the tick");
    Check(server.session.Count("PressStart") == 0 && server.session.Count("PressStop") == 0,
          "no press reached the session");
    Check(server.session.Count("RequestStop") == 0 && server.session.Count("StopAndClose") == 0,
          "the session was neither asked to stop nor to close");
    Check(server.session.OpenedCount() == 0 && server.session.StopsSent() == 0, "nothing was opened or stopped");
    Check(!server.finished, "the Agent is still serving");
    CheckLogLinesAreFixed(server.Logs(), "idle traffic");
}

// Presses whose form is wrong never reach the session, and an id that came with a
// wrong form is not used up.
void TestMalformedPressesAreRefusedAndDoNotUseTheId() {
    Direct d;
    const std::string id = HexId(500);
    std::string upper = id;
    upper[upper.size() - 1] = 'A';
    upper[upper.size() - 2] = 'F';
    struct Case {
        std::string payload;
        const char* code;
        const char* what;
    };
    const std::string good_press = R"("press":"StartLive")";
    const std::vector<Case> cases{
        {R"({"press":"StartLive"})", "UnexpectedField", "no pressId"},
        {R"({"pressId":")" + id + R"("})", "UnexpectedField", "no press"},
        {R"({"press":"StartLive","pressId":")" + id + R"(","extra":1})", "UnexpectedField", "an extra field"},
        {R"({"press":"StartLive","pressId":123})", "InvalidFieldType", "a number as the id"},
        {R"({"press":7,"pressId":")" + id + R"("})", "InvalidFieldType", "a number as the press"},
        {R"({"press":"startlive","pressId":")" + id + R"("})", "UnknownPress", "a press in the wrong case"},
        {R"({"press":"Capture","pressId":")" + id + R"("})", "UnknownPress", "a press that is not in the table"},
        {"{" + good_press + R"(,"pressId":")" + upper + R"("})", "InvalidPressId", "an id in upper case"},
        {"{" + good_press + R"(,"pressId":")" + id.substr(1) + R"("})", "InvalidPressId", "an id one character short"},
        {"{" + good_press + R"(,"pressId":")" + id + R"(0"})", "InvalidPressId", "an id one character long"},
        {"{" + good_press + R"(,"pressId":")" + std::string(32, '0') + R"("})", "InvalidPressId", "an id of zeros"},
        {"{" + good_press + R"(,"pressId":")" + std::string(31, 'a') + R"(g"})", "InvalidPressId", "an id that is not hex"},
        {R"([])", "InvalidFieldType", "an array as the payload"},
        {R"(null)", "InvalidFieldType", "null as the payload"},
    };
    for (const auto& item : cases) {
        const std::string answer = d.Ask(PressEnvelope(item.payload));
        Check(ResultCodeOf(answer) == item.code, std::string(item.what) + " is refused as " + item.code);
        CheckNoNeedle(answer, item.what);
    }
    Check(d.session.Count("PressStart") == 0 && d.session.Count("PressStop") == 0 && d.session.OpenedCount() == 0,
          "no wrong press reached the session");
    // The id of the refused requests was not used: a right press with it is accepted.
    Check(d.Code(PressRequest(9, WpdAgentPress::StartLive, id)) == "PressAccepted",
          "an id that came with a wrong form can still be used once");
    Check(d.session.OpenedCount() == 1, "and that press reached the session once");
}

// What the session says about a press does not change the rule that an id is used
// once: refused or failed presses use the id up, and the session is asked once.
void TestUsedIdsStayUsed() {
    Direct d;
    // refused by the session (the live is not running)
    Check(d.Code(StopRequest(1)) == "PressNotAllowed", "a stop while stopped is refused");
    Check(d.Code(StartRequest(1)) == "PressAlreadySeen", "the id of a refused stop cannot start the live");
    Check(d.session.Count("PressStart") == 0 && d.session.OpenedCount() == 0, "the start with a used id did not reach the session");
    // accepted
    Check(d.Code(StartRequest(2)) == "PressAccepted", "a start with a new id is accepted");
    Check(d.Code(PressRequest(77, WpdAgentPress::StartLive, HexId(2))) == "PressAlreadySeen",
          "the same id again, with another request id, is refused");
    Check(d.Code(PressRequest(78, WpdAgentPress::StopLive, HexId(2))) == "PressAlreadySeen",
          "the same id with the other press is refused as well");
    Check(d.session.Count("PressStart") == 1 && d.session.Count("PressStop") == 1 && d.session.OpenedCount() == 1,
          "the session was asked once for each id");
    // not allowed in the state of the session now
    Check(d.Code(StartRequest(3)) == "PressNotAllowed", "a start while the live runs is refused");
    Check(d.Code(StartRequest(3)) == "PressAlreadySeen", "its id is used up");
    Check(d.session.Count("PressStart") == 2, "the second use was not asked");
    // failed in the session
    d.session.throw_in_press = true;
    Check(d.Code(StopRequest(4)) == "AgentFailure", "a press that failed in the session is answered with a failure");
    d.session.throw_in_press = false;
    Check(d.Code(StopRequest(4)) == "PressAlreadySeen", "the failed press is not run again by sending it again");
    Check(d.session.Count("PressStop") == 2, "the session was not asked a second time");
    Check(d.Code(StopRequest(5)) == "PressAccepted", "a new id is a new press");
    Check(d.session.StopsSent() == 0, "a stop press by itself sends nothing; only the ending does");
}

// The id table is full: the answer for every press. This fixes what the table does now.
void TestPressIdTableFull() {
    Direct d;
    for (unsigned index = 0; index < kWpdAgentPressLedgerCapacity; ++index) {
        const std::string code = d.Code(StopRequest(1000 + index));
        if (code != "PressNotAllowed") {
            Check(false, "a stop is judged by the session while the table has room (got " + code + ")");
            break;
        }
    }
    Check(d.session.Count("PressStop") == static_cast<int>(kWpdAgentPressLedgerCapacity), "every id was asked once");
    const int stops = d.session.Count("PressStop");
    Check(d.Code(StartRequest(5000)) == "PressIdTableFull", "a start with a new id is answered PressIdTableFull");
    Check(d.Code(StopRequest(5001)) == "PressIdTableFull", "a stop with a new id is answered PressIdTableFull");
    Check(d.Code(StopRequest(5001)) == "PressIdTableFull", "the id was not remembered, so it is answered the same again");
    Check(d.session.Count("PressStart") == 0 && d.session.OpenedCount() == 0, "no start reached the session");
    Check(d.session.Count("PressStop") == stops, "no stop with a new id reached the session");
    Check(d.Code(StopRequest(1000)) == "PressAlreadySeen" &&
              d.Code(StopRequest(1000 + static_cast<unsigned>(kWpdAgentPressLedgerCapacity) - 1U)) == "PressAlreadySeen",
          "an id that is in the table is still answered as used");
    Check(d.Code(HelloRequest(1)) == "AgentHello" && d.Code(StateRequest(2)) == "AgentState" &&
              d.Code(FrameRequest(3, "CAM-A")) == "LiveViewFrameUnavailable",
          "hello, state and frame are answered");
    Check(d.session.Count("PressStop") == stops, "reading did not press");
}

// A press that was dispatched but whose answer was never read is not sent again by
// the Agent: it was run once, and the cut pipe ends the Agent, stopping and closing.
void TestUnansweredPressIsNotRunAgain() {
    Server server("unanswered");
    const HANDLE pipe = ConnectClient(server.name, 5000ms);
    Check(pipe != INVALID_HANDLE_VALUE, "connect");
    if (pipe != INVALID_HANDLE_VALUE) {
        (void)SendFrame(pipe, StartRequest(1));
        CloseHandle(pipe);  // the answer is never read
    }
    Check(server.WaitFinished(6000ms), "the Agent ends when an answer could not be delivered");
    server.Join();
    Check(server.result.end == WpdAgentServeEnd::PipeCut && server.result.session_closed, "reported as a cut pipe, closed");
    std::this_thread::sleep_for(200ms);
    Check(server.session.Count("PressStart") == 1 && server.session.Count("PressStop") == 0,
          "the press ran once, and nothing ran it again");
    Check(server.session.OpenedCount() == 1, "the live was started once");
    Check(server.session.Count("RequestStop") == 1 && server.session.Count("StopAndClose") == 1 && server.session.StopsSent() == 1,
          "the live that was started is stopped once and closed once");
    const auto calls = server.session.Calls();
    Check(!calls.empty() && calls.back() == "StopAndClose", "nothing came after the close");
    Check(server.session.IndexOf("PressStart") < server.session.IndexOf("RequestStop"), "the press came before the end");
}

// Nothing leaves that looks like a path, a user or PC name or a device identifier,
// whatever the session says, whatever it throws and whatever the request holds.
void TestNoNeedleInAnyAnswer() {
    for (const auto& [label, text] : NeedleTexts()) {
        {
            Direct d;
            d.session.failure_text = text;
            const std::string answer = d.Ask(StateRequest(1));
            CheckNoNeedle(answer, "a failure text that is a " + label);
            Check(ResultCodeOf(answer) == "AgentFailure", "a failure text that is a " + label + " is not sent");
        }
        {
            Direct d;
            d.session.press_reason = text;
            const std::string answer = d.Ask(StateRequest(1));
            CheckNoNeedle(answer, "a reason that is a " + label);
            Check(ResultCodeOf(answer) == "AgentFailure", "a reason that is a " + label + " is not sent");
        }
        {
            Direct d;
            d.session.throw_in_press = true;
            d.session.throw_message = text;
            const std::string answer = d.Ask(StartRequest(1));
            CheckNoNeedle(answer, "an exception text that is a " + label);
            Check(ResultCodeOf(answer) == "AgentFailure", "a thrown press is answered with a failure");
        }
        {
            Direct d;
            d.session.aliases = {text};
            for (const std::string& request : {HelloRequest(1), StateRequest(2), FrameRequest(3, "CAM-A")}) {
                CheckNoNeedle(d.Ask(request), "an alias that is a " + label);
            }
            Check(d.Code(HelloRequest(4)) == "AgentFailure", "an alias that is a " + label + " is not offered");
        }
        {
            // the same text in the places of a request that an answer could echo
            Direct d;
            std::string quoted;
            for (const char c : text) {
                if (c == static_cast<char>(92) || c == '"') quoted += static_cast<char>(92);
                quoted += c;
            }
            // A request id that has the right form is echoed on purpose, so it is left out here.
            std::vector<std::string> requests{
                Envelope("n-1", quoted, "{}"),
                Envelope("n-2", "press", R"({"press":")" + quoted + R"(","pressId":")" + HexId(1) + R"("})"),
                Envelope("n-3", "press", R"({"press":"StartLive","pressId":")" + quoted + R"("})"),
                Envelope("n-4", "frame", R"({"cameraAlias":")" + quoted + R"("})"),
                Envelope("n-5", "hello", R"({")" + quoted + R"(":1})"),
                R"({"schemaVersion":")" + quoted +
                    R"(","simulation":false,"marker":"WpdDual","requestId":"n-6","operation":"hello","payload":{}})",
                R"({"schemaVersion":"a0.camera-agent.wpd-dual.v1","simulation":false,"marker":")" + quoted +
                    R"(","requestId":"n-7","operation":"hello","payload":{}})",
                quoted,
            };
            if (!IsWpdAgentRequestId(text)) requests.push_back(Envelope(quoted, "hello", "{}"));
            for (const auto& request : requests) CheckNoNeedle(d.Ask(request), "a request that holds a " + label);
            Check(d.session.Count("PressStart") == 0 && d.session.OpenedCount() == 0, "such requests never press");
        }
    }
    // A clean sentence is let through, so the checks above do see the difference.
    Direct d;
    d.session.failure_text = "the live was stopped on the camera";
    const std::string answer = d.Ask(StateRequest(1));
    Check(ResultCodeOf(answer) == "AgentState" && answer.find("the live was stopped on the camera") != std::string::npos,
          "a clean failure sentence is sent");
}

// Every refusal the Agent has, and the log of the run, carry nothing of the kind.
void TestEveryRefusalAndLogLineIsClean() {
    Direct d;
    std::set<std::string> seen;
    const auto ask = [&](const std::string& request, const std::string& what) {
        const std::string answer = d.Ask(request);
        const auto parsed = ParseWpdAgentResponse(answer);
        Check(parsed.ok, what + ": the answer passes the strict reader");
        if (parsed.ok) {
            seen.insert(parsed.response.result_code);
            if (const auto* refusal = std::get_if<WpdAgentRefusalPayload>(&parsed.response.payload)) {
                Check(IsValidWpdAgentText(refusal->detail, kWpdAgentMaxDetailBytes), what + ": the sentence of the refusal is allowed text");
            }
        }
        CheckNoNeedle(answer, what);
        return answer;
    };
    ask(std::string(70000, 'x'), "too large");
    ask("{", "not JSON");
    ask(Envelope("e-1", "hello", R"({"x":1})"), "extra field");
    ask(Envelope("e-2", "hello", R"("x")"), "payload of the wrong type");
    ask(R"({"schemaVersion":"a0.camera-agent.wpd-dual.v1","simulation":false,"marker":"Other","requestId":"e-3","operation":"hello","payload":{}})",
        "wrong marker");
    ask(Envelope("not an id", "hello", "{}"), "bad request id");
    ask(Envelope("e-4", "capture", "{}"), "unknown operation");
    ask(PressEnvelope(R"({"press":"Capture","pressId":")" + HexId(1) + R"("})"), "unknown press");
    ask(PressEnvelope(R"({"press":"StartLive","pressId":"xyz"})"), "bad press id");
    ask(FrameRequest(1, "CAM-Z"), "unregistered alias");
    ask(StopRequest(10), "stop while stopped");
    ask(StopRequest(10), "same id again");
    ask(FrameRequest(2, "CAM-A"), "no frame");
    d.session.throw_in_press = true;
    ask(StartRequest(11), "press that throws");
    d.session.throw_in_press = false;
    ask(StartRequest(12), "start");
    d.session.frame_bytes = kWpdAgentMaxFrameBytes + 1;
    ask(FrameRequest(3, "CAM-A"), "frame over the limit");
    d.session.frame_bytes = 6;
    ask(FrameRequest(4, "CAM-A"), "a frame");
    ask(StateRequest(5), "state");
    ask(HelloRequest(6), "hello");
    for (unsigned index = 0; index < kWpdAgentPressLedgerCapacity + 5U; ++index) {
        if (d.Code(StopRequest(2000 + index)) == "PressIdTableFull") break;
    }
    ask(StopRequest(9000), "table full");
    for (const auto& info : kWpdAgentRejections) {
        Check(seen.count(std::string(info.code)) == 1, "the sweep reached " + std::string(info.code));
    }
    for (const char* success : {"AgentHello", "AgentState", "PressAccepted", "LiveFrame"}) {
        Check(seen.count(success) == 1, std::string("the sweep reached ") + success);
    }
    (void)d.dispatcher.Shutdown();
    CheckLogLinesAreFixed(d.Logs(), "the sweep");
}

// The ending when the check of the parent cannot be made: the parent is taken to be
// gone, and the session is stopped and closed.
void TestParentCheckThatFailsEndsTheAgent() {
    {
        FakeSession session;
        Dispatcher dispatcher(session, GetCurrentProcessId(), []() -> bool { throw std::runtime_error("no"); }, {});
        dispatcher.Tick();
        Check(dispatcher.ParentEnded(), "a check that throws counts as the parent being gone");
        Check(session.Count("RequestStop") == 1 && session.Count("StopAndClose") == 1, "stopped and closed once");
        Check(session.Count("Tick") == 0, "the session got no tick");
    }
    {
        FakeSession session;
        Dispatcher dispatcher(session, GetCurrentProcessId(), {}, {});
        dispatcher.Tick();
        Check(dispatcher.ParentEnded(), "no check at all counts as the parent being gone");
        Check(session.Count("RequestStop") == 1 && session.Count("StopAndClose") == 1, "stopped and closed once");
    }
    {
        // the stop request fails: the close is still done
        FakeSession session;
        session.throw_in_request_stop = true;
        Dispatcher dispatcher(session, GetCurrentProcessId(), [] { return false; }, {});
        Check(!dispatcher.Shutdown(), "a stop request that throws is reported");
        Check(session.Count("StopAndClose") == 1, "but the close was still done");
        Check(dispatcher.SessionFaulted(), "and the session is reported as faulted");
    }
}

// The parent ends while the Agent is waiting, while the live runs, and while a start
// is under way: stop request, then close, once each, and the entry returns.
struct EndedState {
    const char* label;
    bool press_first;
    bool async;
};

void RunParentEndedFrom(const EndedState& state) {
    const std::string what = std::string("parent ended while ") + state.label;
    Server server(state.label, GetCurrentProcessId(), 3000ms, true);
    server.session.async_start = state.async;
    const auto hello = Exchange(server.name, HelloRequest(1));
    Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", what + ": serving");
    if (state.press_first) {
        const auto begin = std::chrono::steady_clock::now();
        const auto press = Exchange(server.name, StartRequest(1));
        Check(press.has_value() && ResultCodeOf(*press) == "PressAccepted", what + ": the start is accepted");
        Check(std::chrono::steady_clock::now() - begin < 2s, what + ": the press is answered at once");
        const auto answer = Exchange(server.name, StateRequest(2));
        const auto parsed = answer ? ParseWpdAgentResponse(*answer) : WpdAgentResponseParse{};
        const auto* payload = parsed.ok ? std::get_if<WpdAgentStatePayload>(&parsed.response.payload) : nullptr;
        Check(payload && payload->cameras.size() == 2 &&
                  payload->cameras[0].state == (state.async ? WpdAgentCameraState::Starting : WpdAgentCameraState::Live) &&
                  !payload->presses[0].allowed && payload->presses[1].allowed == !state.async,
              what + ": state says what is going on");
    }
    server.parent_alive = false;
    Check(WaitUntil([&] { return server.session.Count("RequestStop") == 1; }, 1500ms),
          what + ": the stop request reached the session within a second and a half");
    if (state.async) {
        // the start is still under way: the stop request was not held up, the close is waiting for it
        Check(WaitUntil([&] { return server.session.in_stop_and_close.load(); }, 1500ms), what + ": the close has begun");
        Check(!server.finished, what + ": the entry is still waiting for the start");
        Check(server.session.OpenedCount() == 0, what + ": nothing was opened meanwhile");
        server.session.release_start = true;
    }
    Check(server.WaitFinished(8000ms), what + ": the entry returns");
    server.Join();
    Check(!server.threw, what + ": the entry did not throw");
    Check(server.result.end == WpdAgentServeEnd::ParentEnded && server.result.session_closed, what + ": reported as the parent ending, closed");
    Check(server.session.Count("RequestStop") == 1 && server.session.Count("StopAndClose") == 1, what + ": each end call ran once");
    Check(server.session.IndexOf("RequestStop") < server.session.IndexOf("StopAndClose"), what + ": stop request, then close");
    const auto calls = server.session.Calls();
    Check(!calls.empty() && calls.back() == "StopAndClose", what + ": nothing reached the session after the close");
    Check(server.session.Count("PressStart") == (state.press_first ? 1 : 0) && server.session.Count("PressStop") == 0,
          what + ": the end pressed nothing");
    if (state.async) {
        Check(server.session.start_cancelled == 1 && server.session.OpenedCount() == 0, what + ": the start that came back started nothing");
        Check(server.session.StopsSent() == 0, what + ": nothing was running, so nothing was stopped");
    } else {
        Check(server.session.StopsSent() == (state.press_first ? 1 : 0), what + ": a running live is stopped once, an idle one not at all");
    }
    const auto logs = server.Logs();
    Check(std::count(logs.begin(), logs.end(), std::string("agent_shutdown=begin")) == 1 &&
              std::count(logs.begin(), logs.end(), std::string("agent_shutdown=closed")) == 1,
          what + ": one begin line and one closed line");
    CheckLogLinesAreFixed(logs, what);
    Check(ConnectClient(server.name, 300ms) == INVALID_HANDLE_VALUE, what + ": the pipe is gone after the end");
}

void TestParentEndedFromEveryState() {
    RunParentEndedFrom({"waiting", false, false});
    RunParentEndedFrom({"running", true, false});
    RunParentEndedFrom({"starting", true, true});
}

// A peer that is not the parent, many times over: dropped each time, counted, the
// log gets the first and then every tenth power only, and the Agent never ends.
void TestManyUnknownPeers() {
    Server server("manypeers", GetCurrentProcessId() + 4, 60000ms);  // nobody here is that process
    const unsigned total = 25;
    for (unsigned index = 0; index < total; ++index) {
        const HANDLE pipe = ConnectClient(server.name, 5000ms);
        Check(pipe != INVALID_HANDLE_VALUE, "connect");
        if (pipe == INVALID_HANDLE_VALUE) continue;
        if (index % 3 == 0) (void)SendFrame(pipe, StartRequest(index));
        if (index % 3 == 1) (void)SendFrame(pipe, "{");
        unsigned char byte = 0;
        DWORD read = 0;
        const BOOL ok = ReadFile(pipe, &byte, 1, &read, nullptr);  // returns when the Agent drops the peer
        Check(!(ok && read > 0), "a refused peer gets no answer");
        CloseHandle(pipe);
    }
    Check(WaitUntil([&] { return server.dispatcher.PeerRefusedCount() == total; }, 3000ms), "every peer was counted");
    std::this_thread::sleep_for(300ms);
    Check(!server.finished, "the Agent did not end");
    Check(server.session.Count("StopAndClose") == 0 && server.session.Count("RequestStop") == 0, "the session was not closed");
    const auto calls = server.session.Calls();
    const auto only_ticks = std::all_of(calls.begin(), calls.end(), [](const std::string& name) { return name == "Tick"; });
    Check(only_ticks, "the session saw the tick and nothing that a peer sent");
    Check(server.session.OpenedCount() == 0, "no peer opened anything");
    const auto logs = server.Logs();
    Check(logs.size() == 2 && logs[0] == "agent_peer_refused=1" && logs[1] == "agent_peer_refused=10",
          "the log has the first refusal and the tenth only");
    CheckLogLinesAreFixed(logs, "many peers");
}

// The peer is a real other process (this program, started with an argument that
// makes it a client). It is dropped, and the parent that comes after it is served.
int SpawnOtherProcessClient(const std::string& pipe_name, const char* mode, const std::string& press_id) {
    wchar_t exe[MAX_PATH * 2]{};
    if (GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(sizeof(exe) / sizeof(exe[0]))) == 0) return -1;
    const auto widen = [](const std::string& text) { return std::wstring(text.begin(), text.end()); };
    std::wstring command = std::wstring(L"\"") + exe + L"\" --other-process-client " + widen(pipe_name) + L" " +
                           widen(mode) + L" " + widen(press_id);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &info)) {
        return -1;
    }
    DWORD code = static_cast<DWORD>(-1);
    if (WaitForSingleObject(info.hProcess, 20000) == WAIT_OBJECT_0) {
        GetExitCodeProcess(info.hProcess, &code);
    } else {
        TerminateProcess(info.hProcess, 99);
    }
    CloseHandle(info.hProcess);
    CloseHandle(info.hThread);
    return static_cast<int>(code);
}

// Exit code: 0 = connected and was dropped without an answer, 1 = got an answer, 2 = could not connect.
int RunOtherProcessClient(const std::string& pipe_name, const std::string& mode, const std::string& press_id) {
    const HANDLE pipe = ConnectClient(pipe_name, 5000ms);
    if (pipe == INVALID_HANDLE_VALUE) return 2;
    if (mode == "press") {
        (void)SendFrame(pipe, PressRequest(1, WpdAgentPress::StartLive, press_id));
    } else if (mode == "hello") {
        (void)SendFrame(pipe, HelloRequest(1));
    } else {
        (void)SendFrame(pipe, "{");
    }
    unsigned char byte = 0;
    DWORD read = 0;
    const BOOL ok = ReadFile(pipe, &byte, 1, &read, nullptr);
    CloseHandle(pipe);
    return (ok && read > 0) ? 1 : 0;
}

void TestOtherProcessIsDroppedAndTheParentIsServed() {
    Server server("otherprocess", GetCurrentProcessId(), 60000ms);  // the parent is this process
    const std::string id = HexId(321);
    int dropped = 0;
    for (const char* mode : {"press", "hello", "garbage", "press"}) {
        const int code = SpawnOtherProcessClient(server.name, mode, id);
        Check(code == 0, std::string("another process (") + mode + ") is dropped without an answer");
        if (code == 0) ++dropped;
    }
    Check(WaitUntil([&] { return server.dispatcher.PeerRefusedCount() == static_cast<unsigned>(dropped); }, 3000ms),
          "each of them was counted");
    Check(server.session.Count("RegisteredAliases") == 0 && server.session.Count("State") == 0 &&
              server.session.Count("PressStart") == 0 && server.session.OpenedCount() == 0,
          "none of them reached the session");
    // The press of the dropped process was not remembered: the parent can use the same id.
    const auto hello = Exchange(server.name, HelloRequest(1));
    Check(hello.has_value() && ResultCodeOf(*hello) == "AgentHello", "the parent is served after them");
    const auto press = Exchange(server.name, PressRequest(2, WpdAgentPress::StartLive, id));
    Check(press.has_value() && ResultCodeOf(*press) == "PressAccepted", "the id that a dropped process sent is still new");
    Check(server.session.Count("PressStart") == 1 && server.session.OpenedCount() == 1, "only the parent's press reached the session");
    Check(!server.finished && server.session.Count("StopAndClose") == 0, "the Agent is running");
    const auto logs = server.Logs();
    Check(std::count(logs.begin(), logs.end(), std::string("agent_peer_refused=1")) == 1, "the first refusal is logged once");
    CheckLogLinesAreFixed(logs, "other processes");
    server.parent_alive = false;
    Check(server.WaitFinished(8000ms), "the Agent ends when its parent does");
    server.Join();
    Check(server.result.end == WpdAgentServeEnd::ParentEnded && server.result.session_closed, "closed");
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 5 && std::string(argv[1]) == "--other-process-client") {
        return RunOtherProcessClient(argv[2], argv[3], argv[4]);
    }
    TestDirectHandleEdges();
    TestEndingOrderAndIdempotence();
    TestConcurrentCallsAreSerialised();
    TestNothingStartsByItself();
    TestPressJudgedByTheSessionAndIdsRemembered();
    TestPipeCutBeforeDispatchKeepsServing();
    TestPipeCutAfterDispatch();
    TestLostReadAnswersKeepServingWithTheHook();
    TestFifthLostAnswerInARowEnds();
    TestUnknownPeerIsDroppedAndServingContinues();
    TestRequestDuringClosing();
    TestLifetimeEnd();
    TestSessionFaults();
    TestLoopFailureStillCloses();
    TestParentEndedClosesSession();
    TestRepeatedIdleTrafficOpensNothing();
    TestMalformedPressesAreRefusedAndDoNotUseTheId();
    TestUsedIdsStayUsed();
    TestPressIdTableFull();
    TestUnansweredPressIsNotRunAgain();
    TestNoNeedleInAnyAnswer();
    TestEveryRefusalAndLogLineIsClean();
    TestParentCheckThatFailsEndsTheAgent();
    TestParentEndedFromEveryState();
    TestManyUnknownPeers();
    TestOtherProcessIsDroppedAndTheParentIsServed();
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "wpd camera agent dispatcher contracts passed\n";
    return 0;
}
