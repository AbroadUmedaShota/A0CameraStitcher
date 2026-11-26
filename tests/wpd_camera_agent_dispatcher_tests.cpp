// Tests of the WPD Camera Agent dispatcher, the pipe host entry and the ending
// sequence (wpd_camera_agent_dispatcher.hpp). The session is a fake that records
// every call; the pipe is a real in-process named pipe whose client is this test.
// No camera, no lease, no identity map and no file is touched.

#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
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
    std::atomic<bool> block_stop_and_close{false};
    std::size_t frame_bytes{6};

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
            camera.frame_count = live_ ? 3U : 0U;
            if (live_) camera.frame_age_ms = 20U;
            state.cameras.push_back(camera);
        }
        WpdAgentPressStatus start{WpdAgentPress::StartLive, !live_, live_ ? "live is running" : ""};
        WpdAgentPressStatus stop{WpdAgentPress::StopLive, live_, live_ ? "" : "live is not running"};
        state.presses = {start, stop};
        return state;
    }
    std::optional<WpdAgentRejection> Press(WpdAgentPress press) {
        Scope scope(*this, press == WpdAgentPress::StartLive ? "PressStart" : "PressStop");
        if (throw_in_press) throw std::runtime_error("boom");
        if (press == WpdAgentPress::StartLive) {
            if (live_) return WpdAgentRejection::PressNotAllowed;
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
    void RequestStop() { Scope scope(*this, "RequestStop"); }
    void StopAndClose() {
        Scope scope(*this, "StopAndClose");
        in_stop_and_close = true;
        if (block_stop_and_close) {
            while (!release_stop_and_close) std::this_thread::sleep_for(5ms);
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
    bool live_{false};
    std::atomic<int> opened_{0};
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

// The pipe is cut after a request was dispatched: the entry ends, closing first.
void TestPipeCutAfterDispatch() {
    Server server("cut");
    const HANDLE pipe = ConnectClient(server.name, 5000ms);
    Check(pipe != INVALID_HANDLE_VALUE, "connect");
    if (pipe != INVALID_HANDLE_VALUE) {
        (void)SendFrame(pipe, HelloRequest(1));
        CloseHandle(pipe);  // never reads the answer, never sends the acknowledgment
    }
    Check(server.WaitFinished(6000ms), "the entry ends when an answer could not be delivered");
    server.Join();
    Check(server.result.end == WpdAgentServeEnd::PipeCut, "reported as a cut pipe");
    Check(server.result.session_closed, "closed before returning");
    Check(server.session.Count("StopAndClose") == 1, "closed once");
    Check(server.session.OpenedCount() == 0, "nothing opened");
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
    // still accepting: a fourth peer is dropped as well
    const HANDLE fourth = ConnectClient(server.name, 5000ms);
    Check(fourth != INVALID_HANDLE_VALUE, "a fourth connection is accepted");
    if (fourth != INVALID_HANDLE_VALUE) CloseHandle(fourth);
    Check(WaitUntil([&] { return server.dispatcher.PeerRefusedCount() == 4U; }, 3000ms), "four refusals counted");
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

} // namespace

int main() {
    TestDirectHandleEdges();
    TestEndingOrderAndIdempotence();
    TestConcurrentCallsAreSerialised();
    TestNothingStartsByItself();
    TestPressJudgedByTheSessionAndIdsRemembered();
    TestPipeCutBeforeDispatchKeepsServing();
    TestPipeCutAfterDispatch();
    TestUnknownPeerIsDroppedAndServingContinues();
    TestRequestDuringClosing();
    TestLifetimeEnd();
    TestSessionFaults();
    TestLoopFailureStillCloses();
    TestParentEndedClosesSession();
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "wpd camera agent dispatcher contracts passed\n";
    return 0;
}
