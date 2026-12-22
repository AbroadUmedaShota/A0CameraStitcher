// Contracts of three small parts of the WPD Camera Agent:
//   - the starter thread of the session takes its own COM apartment (multithreaded, explicitly) before it looks for the bodies;
//   - a start that fails while the cameras are made leaves nothing behind that the pair functions could read: the session is blocked, shows
//     both cameras as failed, and the tick, the frame request and the ending do not touch a camera that was never made;
//   - the log filter of the Agent (AgentLogLine) never lets the text of an exception through, and covers every place where the common
//     core writes one.
// The cameras are fakes; no device, no lease, no identity map file and no pipe is touched.
//
// Argument 1: the common core header (read as text, to check that the log filter covers what the core writes).
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/wpd_agent_log_line.hpp"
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
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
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

struct World {
    std::atomic<int> cameras_made{0}, cameras_alive{0}, run_calls{0}, cancel_calls{0};
    std::atomic<bool> second_camera_throws{false};
    std::atomic<bool> only_second_body{false};  // the bodies that are found: CAM-B alone
    std::atomic<std::size_t> camera_count_seen{0};  // LivePairShared::camera_count that the last camera was made with
    std::mutex mutex;
    HRESULT apartment_status{E_FAIL};
    APTTYPE apartment_type{};
    APTTYPEQUALIFIER apartment_qualifier{};
};
World world;
void ResetWorld() {
    world.cameras_made = 0;
    world.cameras_alive = 0;
    world.run_calls = 0;
    world.cancel_calls = 0;
    world.second_camera_throws = false;
    world.only_second_body = false;
    world.camera_count_seen = 0;
    {
        std::lock_guard log_lock(log_mutex);
        log_lines.clear();
    }
    std::lock_guard lock(world.mutex);
    world.apartment_status = E_FAIL;
    world.apartment_type = APTTYPE_CURRENT;
    world.apartment_qualifier = APTTYPEQUALIFIER_NONE;
}

struct FakeBackend {
    std::vector<std::string> ReadRegisteredAliases() { return {"CAM-A", "CAM-B"}; }
    std::vector<RegisteredCamera> Discover() {
        APTTYPE type{};
        APTTYPEQUALIFIER qualifier{};
        const HRESULT status = CoGetApartmentType(&type, &qualifier);
        {
            std::lock_guard lock(world.mutex);
            world.apartment_status = status;
            world.apartment_type = type;
            world.apartment_qualifier = qualifier;
        }
        if (world.only_second_body) return {{"CAM-B", L"body-b"}};
        return {{"CAM-A", L"body-a"}, {"CAM-B", L"body-b"}};
    }
};

struct FakeCamera {
    struct DecodedJpeg {
        std::vector<unsigned char> bytes;
        std::uint64_t number{};
        UINT width{}, height{};
    };
    FakeCamera(LivePairShared& shared, std::string camera_alias, std::wstring camera_id)
        : stopping(shared.stopping), alias(std::move(camera_alias)), id(std::move(camera_id)) {
        if (world.second_camera_throws && world.cameras_made == 1) throw std::runtime_error("cannot make the second camera");
        world.camera_count_seen = shared.camera_count;
        ++world.cameras_made;
        ++world.cameras_alive;
    }
    ~FakeCamera() { --world.cameras_alive; }
    std::atomic<bool>& stopping;
    std::string alias;
    std::wstring id;
    std::wstring failure_status{L"映像取得・制御に失敗しました"};
    std::mutex mutex;
    std::uint64_t frames{};
    Clock::time_point first{}, last{};
    bool opened{}, start_attempted{}, stopped{}, closed{};
    std::atomic<bool> done{}, failed{};
    std::optional<DecodedJpeg> LatestJpeg() {
        std::lock_guard lock(mutex);
        return std::nullopt;
    }
    void CancelStalled() { ++world.cancel_calls; }
    void Run() {
        ++world.run_calls;
        opened = start_attempted = true;
        while (!stopping) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        stopped = closed = true;
        done = true;
    }
};

using Session = WpdCameraAgentSession<FakeCamera, FakeBackend>;

template<class Predicate>
bool WaitFor(Predicate&& predicate, int timeout_ms = 5000) {
    const auto limit = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < limit) {
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
bool LoggedLine(const std::string& line) {
    std::lock_guard lock(log_mutex);
    return std::find(log_lines.begin(), log_lines.end(), line) != log_lines.end();
}
bool LogHolds(const std::string& part) {
    std::lock_guard lock(log_mutex);
    return std::any_of(log_lines.begin(), log_lines.end(), [&](const std::string& line) { return line.find(part) != std::string::npos; });
}
WpdAgentStatePayload StateOf(Session& session) {
    auto answer = session.State();
    if (const auto* state = std::get_if<WpdAgentStatePayload>(&answer)) return *state;
    return {};
}
bool BothCameras(Session& session, WpdAgentCameraState wanted) {
    const auto state = StateOf(session);
    return state.cameras.size() == 2 && state.cameras[0].state == wanted && state.cameras[1].state == wanted;
}
bool Refused(const std::optional<WpdAgentRejection>& answer) { return answer && *answer == WpdAgentRejection::PressNotAllowed; }

// ---------------------------------------------------------------------------------------------------------------------

// The starter thread is new. It must hold an apartment of its own that it took itself, not the implicit one that a thread gets for as
// long as some other thread of the process holds the multithreaded apartment.
void StarterThreadTakesItsOwnApartment() {
    ResetWorld();
    {
        Session session;
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
        check(WaitFor([&] { return world.run_calls == 2; }), "both workers run after the bodies were found");
        {
            std::lock_guard lock(world.mutex);
            check(world.apartment_status == S_OK, "the starter thread has an apartment when it looks for the bodies");
            check(world.apartment_type == APTTYPE_MTA, "the apartment is multithreaded");
            check(world.apartment_qualifier != APTTYPEQUALIFIER_IMPLICIT_MTA, "the apartment was taken by the starter itself, not implied");
        }
        // With both bodies found the line is the line of a pair, the count of the workers is two, and nothing is said to be absent (#460).
        check(WaitFor([&] { return LoggedLine("live_session_started cameras=2"); }), "the start line is the line of a pair");
        check(!LogHolds("absent") && world.camera_count_seen == 2, "no alias is said to be absent, and the workers wait for two");
        check(session.AbsentAliases().empty(), "the session says nothing is absent");
        session.RequestStop();
        session.StopAndClose();
    }
    check(world.cameras_alive == 0, "no camera is left after the session ended");
}

// Only one body is found (#460): one camera is made and one worker runs, the line says which alias is absent (by alias only), and the end
// leaves no camera behind.
void OneBodyIsFound() {
    ResetWorld();
    world.only_second_body = true;
    {
        Session session;
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
        check(WaitFor([&] { return world.run_calls == 1; }), "one worker runs");
        check(WaitFor([&] { return LoggedLine("live_session_started cameras=1 absent=CAM-A"); }), "the start line says the first alias is absent");
        check(session.AbsentAliases() == (std::vector<std::string>{"CAM-A"}), "and so does the session");
        check(world.cameras_made == 1 && world.camera_count_seen == 1, "one camera was made, and the workers wait for one");
        const auto state = StateOf(session);
        check(state.cameras.size() == 2 && state.cameras[0].alias == "CAM-A" && state.cameras[0].state == WpdAgentCameraState::Stopped &&
                  state.cameras[0].failure_text.empty() && state.cameras[1].state == WpdAgentCameraState::Starting,
            "the absent camera says stopped, the other one is starting");
        check(!LogHolds("live_start_failed"), "no failure was logged");
        session.RequestStop();
        session.StopAndClose();
        check(world.run_calls == 1, "no second worker was started by the end");
    }
    check(world.cameras_alive == 0, "no camera is left after the session ended");
}

// A start that cannot make its second camera: nothing runs, the pair is blocked, and nothing reads the cameras that are not there.
void StartThatFailsWhileMakingCameras() {
    ResetWorld();
    world.second_camera_throws = true;
    {
        Session session;
        check(!session.Press(WpdAgentPress::StartLive).has_value(), "StartLive is accepted");
        check(WaitFor([&] { return BothCameras(session, WpdAgentCameraState::Failed); }), "both cameras say failed");
        const auto state = StateOf(session);
        check(state.cameras.size() == 2 && state.cameras[0].failure_text == kAgentFailureBlocked && state.cameras[1].failure_text == kAgentFailureBlocked,
            "with the fixed sentence of a blocked session");
        check(world.run_calls == 0, "no worker was started");
        check(world.cameras_made == 1, "only the first camera was made");
        const auto frame = session.Frame("CAM-A");
        check(std::holds_alternative<WpdAgentRejection>(frame) && std::get<WpdAgentRejection>(frame) == WpdAgentRejection::LiveViewFrameUnavailable,
            "no frame is read from a camera that was not made");
        for (int i = 0; i < 40; ++i) {
            session.Tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(world.cancel_calls == 0 && world.run_calls == 0, "the tick calls no watchdog and starts nothing");
        check(Refused(session.Press(WpdAgentPress::StartLive)) && Refused(session.Press(WpdAgentPress::StopLive)), "no press is allowed in a blocked session");
        session.RequestStop();
        bool threw = false;
        try {
            session.StopAndClose();
        } catch (const std::exception&) {
            threw = true;
        }
        check(threw, "the ending reports that the session was not confirmed closed");
        check(world.cameras_made == 1 && world.run_calls == 0, "the ending made and started nothing");
    }
    check(world.cameras_alive == 0, "the camera that was made is destroyed with the session");
}

// ---------------------------------------------------------------------------------------------------------------------

bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void LogFixedLinesPassUnchanged() {
    for (const char* line : {"lease=acquired", "refused=arguments", "agent_shutdown=closed", "live_session_started cameras=2",
             "live_session_started cameras=1 absent=CAM-B", "live_session_started cameras=1 absent=CAM-A", "inventory registered=2 bound=1 SDK=0",
             "CAM-A control=1 error=0 dispatch=0x0 command=0x0 mtp=0x2001", "inventory registered=2 bound=2 SDK=0",
             "CAM-B transfer_error=3 received=0 end_attempted=0 end_confirmed=0", "simultaneous_overlap_seconds=2.500000 result=PASS",
             "CAM-A shutdown_transfers_drained=1", "failed=lease category=camera_control_busy"})
        check(AgentLogLine(line) == line, line);
}

void LogNeverCarriesTheTextOfAnException() {
    const std::string path = "C:\\Users\\fake-user\\AppData\\Local\\A0CameraStitcher\\phase0\\camera-map-wpd.json";
    const std::string unix_path = "/home/fake-user/camera-map-wpd.json";
    const std::string texts[] = {
        "filesystem error: cannot open file [" + path + "]",
        "cannot read " + path,
        "fake-user",
        unix_path,
        "open hr=0x80070005 " + path,
        "unknown step hr=0x1",
        "fake-user hr=0x1",
        "",
        "caf\xc3\xa9",
    };
    const std::string markers[] = {" failure: ", " thread failure: ", " stop failure: ", " close failure: ", " peer_camera_end_observation_failed: "};
    for (const auto& marker : markers)
        for (const auto& text : texts) {
            const std::string out = AgentLogLine("CAM-A" + marker + text);
            check(!Contains(out, "fake-user") && !Contains(out, "C:") && !Contains(out, "AppData") && !Contains(out, "camera-map") &&
                      !Contains(out, "\\") && !Contains(out, "/") && !Contains(out, "filesystem") && !Contains(out, "cannot"),
                out.c_str());
            check(out.rfind("CAM-A ", 0) == 0 || out == kAgentLogWithheldLine, out.c_str());
        }
    // The alias before the marker is a name of the registered kind or it is not kept.
    check(AgentLogLine(path + " failure: x").rfind("unknown failure", 0) == 0 || AgentLogLine(path + " failure: x") == kAgentLogWithheldLine,
        "an alias that is a path is not kept");
    check(!Contains(AgentLogLine("fake-user-with-a-name-longer-than-sixteen failure: x"), "fake-user"), "a long name before the marker is not kept");
    // The shapes that are kept.
    check(AgentLogLine("CAM-A failure: frame transfer failed") == "CAM-A failure code=5", "a cause that the worker names becomes its code");
    check(AgentLogLine("CAM-B thread failure: worker COM initialize hr=0x80010106") == "CAM-B thread_failure code=101 step=worker_COM_initialize hr=0x80010106",
        "the step and the result of a failed call");
    check(AgentLogLine("CAM-A stop failure: Live View control rejected") == "CAM-A stop_failure code=6", "stop failure");
    check(AgentLogLine("CAM-A close failure: invalid identity") == "CAM-A close_failure code=15", "close failure");
    check(AgentLogLine("CAM-A peer_camera_end_observation_failed: not JPEG") == "CAM-A peer_camera_end_observation_failed code=16", "peer end");
    check(AgentLogLine("CAM-A failure: Live View diagnostic read failed: 3 dispatch=0x0 command=0x80004005 mtp=0x2019") ==
              "CAM-A failure code=100 detail=3 dispatch=0x0 command=0x80004005 mtp=0x2019",
        "the numbers of a failed read");
    check(AgentLogLine("CAM-A failure: Live View diagnostic read failed: " + path) == "CAM-A failure code=100", "a read failure with a path keeps no detail");
    check(AgentLogLine("CAM-A failure: something else entirely") == "CAM-A failure code=0", "an unknown cause is code 0");
    // Lines with a character that a fixed line never holds, and long lines, are replaced.
    check(AgentLogLine("mapped " + path) == kAgentLogWithheldLine, "a line with a backslash is replaced");
    check(AgentLogLine("mapped " + unix_path) == kAgentLogWithheldLine, "a line with a slash is replaced");
    check(AgentLogLine("name \xe3\x83\xa6\xe3\x83\xbc\xe3\x82\xb6\xe3\x83\xbc") == kAgentLogWithheldLine, "a line with non-ASCII text is replaced");
    check(AgentLogLine(std::string(kAgentLogLineMaxLength + 1, 'a')) == kAgentLogWithheldLine, "a line that is too long is replaced");
    check(AgentLogLine(std::string(kAgentLogLineMaxLength, 'a')) == std::string(kAgentLogLineMaxLength, 'a'), "a line at the limit is kept");

    // The job line of the live estimate (#467): too long for one line once it has numbers, and "value/limit" holds a slash. It is written
    // as several lines that each pass the filter unchanged; nothing but numbers and codes of the strict shape is taken apart.
    const std::string head = "C live_registration job=full reason=button accept=kept-previous failure=prediction-uncertain,residual-shape";
    {
        // A short line without a slash stays the one line it was.
        const std::string line = head + " detail=estimate_state=undetermined seam=1 blocks=0 exceeded=none quality_accepted=0";
        check(AgentEstimateJobLines(line).empty(), "a short job line is not taken apart");
        check(AgentLogLine(line) == line, "a short job line is written as it is");
    }
    {
        std::string line = head + " detail=estimate_state=undetermined";
        std::vector<std::string> words;
        for (int index = 0; index < 60; ++index) words.push_back("value_" + std::to_string(index) + "=-" + std::to_string(index) + ".125e-05");
        for (const auto& word : words) line += " " + word;
        line += " exceeded=rx:3.75/3.5,tx:-12.5/10 quality_accepted=0";
        check(line.size() > kAgentLogLineMaxLength, "the job line of the test is longer than a line may be");
        check(AgentLogLine(line) == kAgentLogWithheldLine, "the filter alone still withholds the long job line");
        const auto parts = AgentEstimateJobLines(line);
        check(parts.size() >= 2 && parts.size() <= kAgentEstimateJobMaxLines, "a long job line is written as a few lines");
        std::string joined;
        for (std::size_t index = 0; index < parts.size(); ++index) {
            const auto& part = parts[index];
            check(part.size() <= kAgentLogLineMaxLength && AgentLogLine(part) == part, "each part passes the filter unchanged");
            const std::string start = index == 0 ? std::string(kAgentEstimateJobFirstWords)
                                                 : std::string(kAgentEstimateJobMoreWords) + std::to_string(index + 1);
            check(part.rfind(start + " ", 0) == 0, "each part begins with its own words");
            joined += part.substr(start.size());
        }
        // The words are the line's own, in order, with '|' for the '/' between two numbers.
        std::string expected = line.substr(kAgentEstimateJobFirstWords.size());
        for (char& character : expected)
            if (character == '/') character = '|';
        check(joined == expected, "the parts hold every word of the line once, in order");
        check(joined.find("exceeded=rx:3.75|3.5,tx:-12.5|10") != std::string::npos, "value and limit are written with a bar");
    }
    {
        // A short line with "value/limit" is written as one line, with the bar.
        const std::string line = head + " detail=estimate_state=out-of-envelope exceeded=rz:1.5/1 quality_accepted=0";
        const auto parts = AgentEstimateJobLines(line);
        check(parts.size() == 1 && parts[0] == head + " detail=estimate_state=out-of-envelope exceeded=rz:1.5|1 quality_accepted=0",
            "a short job line with value/limit is one line");
    }
    // Not of the strict shape: the result is empty, and the filter withholds the line as before. The long lines are made of short
    // words, so each is refused for the one fault it names; the same line without the fault is taken apart.
    std::string filler;
    for (int index = 0; index < 60; ++index) filler += " k" + std::to_string(index) + "=1.25";
    const std::string long_line = head + " detail=x=1" + filler;
    check(long_line.size() > kAgentLogLineMaxLength && long_line.size() < kAgentEstimateJobMaxLength, "the long line of the test is between the two limits");
    check(!AgentEstimateJobLines(long_line).empty(), "the long line without a fault is taken apart");
    std::string too_long = head + " detail=x=1";
    while (too_long.size() <= kAgentEstimateJobMaxLength) too_long += " k=1.25";
    for (const std::string& line : {
             head + " detail=" + unix_path,                                    // a path: a slash beside a letter
             head + " detail=cannot open " + unix_path,                        // a sentence
             head + " detail=" + path,                                         // a backslash
             head + " detail=a/1",                                             // a slash beside a letter
             head + " detail=1/",                                              // a slash at the end
             long_line + " word",                                              // a word that is not key=value
             long_line + " Key=1",                                             // an upper case key
             long_line + " k=(1)",                                             // a character outside the list
             long_line + " k=a\\b",                                            // a backslash in a long line
             long_line + " k=a/b",                                             // a slash beside a letter in a long line
             long_line + "  k=1",                                              // two spaces
             long_line + " k=1 ",                                              // a space at the end
             long_line + " position_check_detail=bad allocation",              // the text of an exception: a sentence
             long_line + " position_check_detail=overflow",                    // the text of an exception: one word
             head + " detail=x=1 position_check_detail=overflow k=1/2",        // the same in a short line
             too_long,                                                         // longer than is taken apart
             "C live_placement serial=1" + filler + " k=1/2",                  // another line
             "CAM-A failure:" + filler}) {
        check(AgentEstimateJobLines(line).empty(), "a line that is not a job line of the strict shape is not taken apart");
    }
    {
        // The limits: a line of exactly the length of one line and one a character longer, and the most lines a job line is written as.
        std::string exact = head + " detail=x=1/2 pad=";
        exact += std::string(kAgentLogLineMaxLength - exact.size(), '1');
        const auto one = AgentEstimateJobLines(exact);
        check(exact.size() == kAgentLogLineMaxLength && one.size() == 1 && one[0].size() == kAgentLogLineMaxLength, "a job line of exactly one line's length is one line");
        const auto two = AgentEstimateJobLines(exact + "1");
        check(two.size() == 2 && two[0].size() <= kAgentLogLineMaxLength && two[1].size() <= kAgentLogLineMaxLength, "a job line one character longer is two lines");
        std::string many = head + " detail=x=1";
        const std::string wide = " wide=" + std::string(300, '1');
        for (std::size_t count = 0; count < kAgentEstimateJobMaxLines - 1; ++count) many += wide;
        check(many.size() <= kAgentEstimateJobMaxLength && AgentEstimateJobLines(many).size() == kAgentEstimateJobMaxLines, "the most lines a job line is written as");
    }
    check(AgentLogLine(head + " detail=" + unix_path) == kAgentLogWithheldLine, "a job line with a path is still withheld");
}

// Every place where the core writes the text of an exception goes through a marker that the filter knows, and every step that the core
// names in a failed call is in the filter's list. A new place or a new step that the filter does not know fails here.
void LogCoversWhatTheCoreWrites(const std::string& core_path) {
    std::ifstream stream(core_path, std::ios::binary);
    std::stringstream buffer;
    buffer << stream.rdbuf();
    const std::string core = buffer.str();
    check(core.size() > 1000, "the core header was read");
    int what_sites = 0;
    std::size_t at = 0;
    while ((at = core.find("what()", at)) != std::string::npos) {
        const std::size_t line_start = core.rfind('\n', at) == std::string::npos ? 0 : core.rfind('\n', at);
        const std::size_t line_end = core.find('\n', at);
        const std::string line = core.substr(line_start, line_end - line_start);
        if (line.find("Log(") != std::string::npos) {
            ++what_sites;
            const std::regex literal("\"( [a-z_ ]+: )\"");
            std::smatch match;
            check(std::regex_search(line, match, literal), "a Log of what() names its marker in a literal");
            if (std::regex_search(line, match, literal)) {
                const std::string probe = "CAM-A" + match[1].str() + "C:\\Users\\fake-user\\x";
                const std::string out = AgentLogLine(probe);
                check(!Contains(out, "fake-user") && out.rfind("CAM-A ", 0) == 0 && Contains(out, "code="), out.c_str());
            }
        }
        at += 6;
    }
    check(what_sites >= 5, "the core has the places that the filter was written for");
    int steps = 0;
    const std::regex check_call("Check\\([^;]*?,\\s*\"([^\"]+)\"\\)");
    for (auto it = std::sregex_iterator(core.begin(), core.end(), check_call); it != std::sregex_iterator(); ++it) {
        const std::string step = (*it)[1].str();
        if (step == "A0 WPD Dual Preview") continue;  // a client name, not a step
        ++steps;
        const std::string out = AgentLogLine("CAM-A failure: " + step + " hr=0x80004005");
        check(Contains(out, "code=101"), (step + " is not a step that the filter knows").c_str());
    }
    check(steps >= 20, "the steps of the core were found");
}

}  // namespace

int main(int argc, char** argv) {
    StarterThreadTakesItsOwnApartment();
    OneBodyIsFound();
    StartThatFailsWhileMakingCameras();
    LogFixedLinesPassUnchanged();
    LogNeverCarriesTheTextOfAnException();
    if (argc >= 2) {
        LogCoversWhatTheCoreWrites(argv[1]);
    } else {
        check(false, "the path of the core header is given");
    }
    std::cout << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
