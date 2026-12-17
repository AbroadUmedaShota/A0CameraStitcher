// A camera-free measurement of the real stage 2 session's share of the host lock, through the real stage 2 dispatcher and session of
// tests/agent_stage2_harness.hpp (fake cameras that publish 640 x 424 frames, a temporary settings folder with a condition v3, and the Agent's own
// JPEG encoder). The stage 2 dispatcher takes its host lock for the whole of Handle, as the stage 3 dispatcher does, and the stage 3 session calls
// this same stage 2 session under it, so the numbers here are the stage 2 share of what the stage 3 Handle holds. It is not a test: it has no pass
// or fail line, it prints numbers, and it is not registered with ctest. tests/agent_lock_hold_bench.cpp measures the stage 3 session's own share.
//
// What is measured:
//  1. compositeFrame with the real picture: the session's CompositeFrame (the by-value copy of the shown picture and the payload's second JPEG
//     copy) and the whole Handle call, next to plain copies of the JPEG and of a pixel buffer of the picture's size (the pixels of the shown
//     picture are copied with it; their size is taken as 4 bytes a pixel, which is an assumption).
//  2. StartLive after a stop: the Handle call of the press, whose session work is the joins of the lanes, the hand lane's drain, the condition
//     read, the runtime and the lanes' threads (BeginLanesOrThrow). The first start of the process and the later ones are printed apart.
//  3. StartLive while a hand check still runs (StartLiveRefusedWhileACheckIsHeld in agent_stage2_host_tests.cpp): the press is refused at once
//     (#457; it used to wait for the check inside the lock). A second thread asks for the state every 100 ms meanwhile; its slowest call is the
//     time the lock was not available. The check is released after 0.25, 1 and 5.5 seconds, and the StartLive that is taken afterwards is timed.
//
// Arguments: the repository root and the shared rig profile v2 fixture folder, as agent_stage2_host_tests.cpp takes them. Run it alone. It writes a
// temporary settings folder and removes it. It never touches the real settings folder, the real records or a camera.
#include <cmath>
#include <cstdio>

#include "agent_stage2_harness.hpp"

#include "a0/phase0/experimental/agent_stage2_jpeg.hpp"

namespace {
using BenchClock = std::chrono::steady_clock;
volatile std::uint64_t g_sink = 0;

template<class Work>
double TimeMs(Work&& work) {
    const auto begin = BenchClock::now();
    work();
    return std::chrono::duration<double, std::milli>(BenchClock::now() - begin).count();
}

void Print(const std::string& label, std::vector<double> values, const std::string& extra = {}) {
    if (values.empty()) {
        std::printf("%-44s no values%s%s\n", label.c_str(), extra.empty() ? "" : "  ", extra.c_str());
        return;
    }
    std::sort(values.begin(), values.end());
    const auto rank = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(values.size())));
    const double p95 = values[std::min(values.size(), std::max<std::size_t>(rank, 1U)) - 1U];
    std::printf("%-44s n=%-4zu min=%9.3f med=%9.3f p95=%9.3f max=%9.3f ms%s%s\n", label.c_str(), values.size(), values.front(),
        values[values.size() / 2U], p95, values.back(), extra.empty() ? "" : "  ", extra.c_str());
}

std::string MiB(std::size_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2fMiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return text;
}

WpdAgentStage2Boundaries RealEncoderBoundaries(const fs::path& folder) {
    auto boundaries = Boundaries(folder);
    boundaries.encoder = [](const LiveFramePixels& pixels) { return AgentCompositeJpegOnLaneThread(pixels); };
    return boundaries;
}

std::string StateWire() {
    WpdAgentV2Request request;
    request.request_id = "bench-state";
    request.operation = WpdAgentV2Operation::State;
    return BuildWpdAgentV2Request(request);
}

// One press through the dispatcher, timed from before Handle to after it. The answer is not read back.
double TimedPressMs(Agent& agent, WpdAgentV2Press press) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Press;
    request.press = press;
    request.press_id = NextPressId();
    request.direction = WpdAgentV2Direction::Left;
    request.size = WpdAgentV2StepSize::Coarse;
    request.seen_serial = 0;
    const auto wire = BuildWpdAgentV2Request(request);
    std::string answer;
    const double ms = TimeMs([&] { answer = agent.dispatcher.Handle(wire); });
    g_sink = g_sink + answer.size();
    return ms;
}

bool PictureShown(Agent& agent) {
    return PumpUntil(agent, [&] { return CompositeFrame(agent).has_value(); });
}

// 1. compositeFrame with the real picture.
void SceneComposite(const fs::path& folder) {
    std::puts("\n== 1. compositeFrame with the real picture ==");
    Agent agent(RealEncoderBoundaries(folder));
    const auto picture = StartAndDraw(agent);
    if (!picture) {
        std::puts("no picture was drawn; the scene is skipped");
        return;
    }
    const std::size_t jpeg_bytes = picture->jpeg.size();
    const std::size_t pixel_bytes = static_cast<std::size_t>(picture->width) * picture->height * 4U;
    char what[128];
    std::snprintf(what, sizeof what, "picture=%ux%u jpeg=%s pixels(assumed 4 B each)=%s", picture->width, picture->height, MiB(jpeg_bytes).c_str(),
        MiB(pixel_bytes).c_str());
    std::puts(what);
    WpdAgentV2Request request;
    request.request_id = "bench-composite";
    request.operation = WpdAgentV2Operation::CompositeFrame;
    const auto wire = BuildWpdAgentV2Request(request);
    std::vector<double> session_calls, handle_calls, jpeg_copy, pixel_copy;
    for (int round = 0; round < 300; ++round) {
        session_calls.push_back(TimeMs([&] {
            const auto answer = agent.session.CompositeFrame();
            if (const auto* payload = std::get_if<WpdAgentV2CompositeFramePayload>(&answer)) g_sink = g_sink + payload->jpeg.size();
        }));
        handle_calls.push_back(TimeMs([&] { g_sink = g_sink + agent.dispatcher.Handle(wire).size(); }));
        jpeg_copy.push_back(TimeMs([&] {
            const std::vector<std::uint8_t> copy = picture->jpeg;
            g_sink = g_sink + copy.back();
        }));
        pixel_copy.push_back(TimeMs([&] {
            const std::vector<std::uint8_t> source(pixel_bytes, 0x33);
            const std::vector<std::uint8_t> copy = source;
            g_sink = g_sink + copy.back();
        }));
    }
    Print("session.CompositeFrame() (copies only)", session_calls);
    Print("dispatcher.Handle(compositeFrame)", handle_calls);
    Print("  plain copy of the jpeg", jpeg_copy);
    Print("  plain fill + copy of a pixel buffer", pixel_copy, "(the fill is in the time: read it as an upper bound of one pixel copy)");
    StopAndWait(agent);
}

// 2. StartLive after a stop.
void SceneStart(const fs::path& folder) {
    std::puts("\n== 2. StartLive: one Handle call of the press ==");
    Agent agent(RealEncoderBoundaries(folder));
    std::vector<double> first, later, stops;
    for (int cycle = 0; cycle < 6; ++cycle) {
        const double start = TimedPressMs(agent, WpdAgentV2Press::StartLive);
        (cycle == 0 ? first : later).push_back(start);
        if (!PictureShown(agent)) {
            std::puts("no picture was drawn after the start; the scene stops");
            break;
        }
        stops.push_back(TimedPressMs(agent, WpdAgentV2Press::StopLive));
        if (!PumpUntil(agent, [&] { return State(agent).presses[0].allowed; })) {
            std::puts("Live did not stop; the scene stops");
            break;
        }
    }
    Print("StartLive, first of the process", first);
    Print("StartLive, after a stop", later);
    Print("StopLive", stops);
}

// 3. StartLive while a hand check still runs.
void SceneStartBehindACheck(const fs::path& folder) {
    std::puts("\n== 3. StartLive while a hand check runs (the press is refused at once; then the start that is taken after the release) ==");
    for (const int release_after_ms : {250, 1000, 5500}) {
        ClearLog();
        world.check_held = false;
        Agent agent(RealEncoderBoundaries(folder));
        if (!StartAndDraw(agent)) {
            std::puts("no picture was drawn; the scene is skipped");
            return;
        }
        const auto serial = State(agent).placement.serial;
        const int entered = world.checks_entered;
        world.check_held = true;
        Expect(Step(agent, WpdAgentV2Direction::Right, serial) == "PressAccepted", "the step that starts the held check is taken");
        const auto limit = BenchClock::now() + std::chrono::seconds(10);
        while (world.checks_entered == entered && BenchClock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        Expect(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted", "StopLive is taken");
        Expect(PumpUntil(agent, [&] {
            const auto stopped = State(agent);
            return stopped.cameras.size() == 2 && stopped.cameras[0].state == WpdAgentCameraState::Stopped &&
                stopped.cameras[1].state == WpdAgentCameraState::Stopped;
        }), "Live stops while the check is held");
        const auto state_wire = StateWire();
        std::atomic<bool> stop{false};
        std::vector<double> state_calls;
        std::thread poller([&] {
            auto next = BenchClock::now();
            while (!stop.load()) {
                state_calls.push_back(TimeMs([&] { g_sink = g_sink + agent.dispatcher.Handle(state_wire).size(); }));
                next += std::chrono::milliseconds{100};
                std::this_thread::sleep_until(next);
            }
        });
        std::thread release([release_after_ms] {
            std::this_thread::sleep_for(std::chrono::milliseconds(release_after_ms));
            world.check_held = false;
        });
        const double press_ms = TimedPressMs(agent, WpdAgentV2Press::StartLive);   // refused at once while the check is held
        release.join();
        stop = true;
        poller.join();
        Expect(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }), "StartLive is allowed again once the check has ended");
        const double start_ms = TimedPressMs(agent, WpdAgentV2Press::StartLive);   // the start that is taken after the release
        const double slowest_state = state_calls.empty() ? 0.0 : *std::max_element(state_calls.begin(), state_calls.end());
        std::printf("check released after %5d ms: refused StartLive took %9.3f ms; state calls meanwhile n=%zu, slowest %9.3f ms; StartLive after the release %9.3f ms\n",
            release_after_ms, press_ms, state_calls.size(), slowest_state, start_ms);
        (void)PictureShown(agent);
    }
}
} // namespace

int main(int argc, char* argv[]) {
    int failed = 0;
    fs::path settings;
    try {
        if (argc < 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path fixtures = argv[2];
        const std::string only = argc > 3 ? argv[3] : "";
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        settings = MakeSettings("lock-bench", false, kRegion);
        const std::array<std::pair<const char*, void (*)(const fs::path&)>, 3> scenes{{{"composite", SceneComposite}, {"start", SceneStart},
            {"behind-check", SceneStartBehindACheck}}};
        for (const auto& [name, scene] : scenes) {
            if (!only.empty() && only != name) continue;
            try {
                scene(settings);
            } catch (const std::exception& error) {
                ++failed;
                std::printf("scene %s stopped: %s\n", name, error.what());
            }
        }
    } catch (const std::exception& error) {
        std::printf("the bench could not start: %s\n", error.what());
        if (!settings.empty()) RemoveAll(settings);
        return 1;
    }
    if (!settings.empty()) RemoveAll(settings);
    std::printf("\ndone (%d scenes stopped early, %d harness checks failed); sink=%llu\n", failed, failures, static_cast<unsigned long long>(g_sink));
    return 0;
}
