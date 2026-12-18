#pragma once
// The camera-free host of the stage 2 Camera Agent, shared by the host tests and the agreement tests: the real stage 2 dispatcher (wpd_camera_agent_v2_dispatcher.hpp)
// in front of the real stage 2 session (wpd_camera_agent_v2_session.hpp), which keeps the real stage 1 session under it. Only the outside is
// replaced: the cameras (fake workers that publish 640 x 424 frames), the backend of the registered bodies, the settings folder (a temporary folder
// with a condition v3 made by the development tool from the shared rig profile fixture), and the JPEG encoder (a stand-in that writes the SHA-256
// of the pixels between SOI and EOI). Every answer is read back with the strict reader of the client (wpd_camera_agent_v2_response_reader.hpp).
//
// The header is included once per test file, first. It opens an anonymous namespace of its own (the includes of the session go inside it, as in
// the Agent's main), so everything below is private to the translation unit.
//
// The condition files of these tests are made in one place, MakeToolCondition (the development tool's writers). The tests reach the condition
// writer library only through it; the Agent links no writer.
#include "a0/m2/experimental/fixed_composite_condition.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/phase0/experimental/agent_stage2_composite.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/agent_stage2_hand.hpp"
#include "a0/phase0/experimental/agent_stage2_level.hpp"
#include "a0/phase0/experimental/d810_level_average.hpp"
#include "a0/phase0/experimental/d810_level_text.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v3.hpp"
#include "a0/phase0/experimental/preview_lifecycle.hpp"
#include "a0/phase0/experimental/preview_mount_settings.hpp"
#include "a0/phase0/experimental/preview_shutdown.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_dispatcher.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_response_reader.hpp"
#include "a0/phase0/experimental/wpd_live_pair.hpp"
#include "a0/phase0/experimental/wpd_live_view_transfer.hpp"
#include "a0/phase0/experimental/wpd_product_live_gate.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/wpd_identity.hpp"
#include "synthetic_live_view_maps.hpp"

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
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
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
#include <variant>
#include <vector>

using namespace a0::phase0;
using namespace a0::phase0::experimental;
using Microsoft::WRL::ComPtr;
namespace m2=a0::m2::experimental;
namespace fs=std::filesystem;
#pragma warning(disable : 4505)
namespace {
std::mutex log_mutex;
std::vector<std::string> log_lines;
// Every line of the whole run (never cleared), for the sweep of what a log line must not carry.
std::vector<std::string> all_log_lines;
void Log(const std::string& value) {
    std::lock_guard lock(log_mutex);
    log_lines.push_back(value);
    all_log_lines.push_back(value);
}
#include "a0/phase0/experimental/wpd_live_camera_core.hpp"
#include "a0/phase0/experimental/wpd_product_live_camera.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_session.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_session.hpp"

int failures = 0, checks = 0;
// Not "Check": the common core of the camera has a Check of its own (HRESULT, step) in the same namespace.
void Expect(bool value, const std::string& what) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAILED: " << what << "\n";
    }
}
#define CHECK(expr) Expect((expr), #expr)

std::vector<std::string> LogCopy() {
    std::lock_guard lock(log_mutex);
    return log_lines;
}
void ClearLog() {
    std::lock_guard lock(log_mutex);
    log_lines.clear();
}
bool LogHas(const std::string& part) {
    for (const auto& line : LogCopy()) if (line.find(part) != std::string::npos) return true;
    return false;
}
std::string ReadAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void WriteAll(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}
fs::path TempParent() {
    char* value = nullptr;
    size_t length = 0;
    if (_dupenv_s(&value, &length, "A0_TEST_TMPDIR") == 0 && value != nullptr) {
        const std::string text(value);
        std::free(value);
        if (!text.empty()) return fs::path(text);
    }
    return fs::temp_directory_path();
}

// ---------------------------------------------------------------------------------------------------------------------
// The fake world: the frames the cameras publish, the level they carry, and the bodies the backend finds.
// ---------------------------------------------------------------------------------------------------------------------
constexpr UINT kFrameWidth = 640, kFrameHeight = 424;

Pixels TexturedPixels(unsigned seed) {
    Pixels p;
    p.width = kFrameWidth;
    p.height = kFrameHeight;
    p.bytes.resize(static_cast<size_t>(p.width) * p.height * 4);
    for (UINT y = 0; y < p.height; ++y)
        for (UINT x = 0; x < p.width; ++x) {
            const unsigned base = 50 + (x * 3 + y * 2 + seed * 17) % 120;
            const bool bar = (x / 11 + y / 7 + seed) % 6 == 0;
            auto* px = &p.bytes[(static_cast<size_t>(y) * p.width + x) * 4];
            for (unsigned c = 0; c < 3; ++c) px[c] = static_cast<BYTE>(std::min(255u, base + (bar ? 60u : 0u) + c * 7));
            px[3] = 0;
        }
    return p;
}

struct World {
    std::mutex mutex;
    Pixels a = TexturedPixels(1), b = TexturedPixels(2);
    std::optional<D810LevelSample> level_a, level_b;
    // How long the backend takes to find the bodies (the starter thread of a StartLive waits this long).
    std::atomic<int> discover_ms{0};
    // The bodies looked for, cameras made and answers of the stage 1 frame operation read from memory (the one reader of LatestJpeg: the stage 2
    // lanes read the pixels of the cameras directly), and a switch that holds the frames where they are.
    std::atomic<int> discover_calls{0}, cameras_made{0}, jpeg_reads{0};
    std::atomic<bool> frames_held{false};
    // Camera B alone stops publishing (it keeps running, as a camera that has stopped answering); the backend finds one body only.
    std::atomic<bool> hold_b{false}, discover_one{false};
    // The check of a hand step can be held inside the gate (the session's test boundary): while `check_held`, a check that entered waits, for
    // kCheckHoldLimit at most (then `check_hold_expired` is set and the check goes on, so a failing scene ends instead of waiting for ctest).
    std::atomic<bool> check_held{false}, check_hold_expired{false};
    std::atomic<int> checks_entered{0};
    // A camera was destroyed (its worker ended and the session let it go), and what ran after that: the encoder of C (an encoder may be made
    // slow, so that a picture is being made when the ending begins) and the checks of a hand step.
    std::atomic<bool> cameras_gone{false};
    std::atomic<int> encoder_delay_ms{0}, encoder_after_gone{0}, checks_after_gone{0};
    // The encoder can be held inside its call (the loop of C is then in the middle of a picture and cannot end), for 60 seconds at most (then
    // `encoder_hold_expired` is set and the call goes on). `encoder_blocked` counts the calls that were held.
    std::atomic<bool> encoder_held{false}, encoder_hold_expired{false};
    std::atomic<int> encoder_blocked{0};
    // The identifiers of the two bodies the backend finds (a test may put recognisable ones).
    std::wstring body_a{L"body-a"}, body_b{L"body-b"};
    // The cameras made, in the order they were made: the alias and the body each was opened on (a test may clear it).
    std::mutex made_mutex;
    std::vector<std::pair<std::string, std::wstring>> made;
};
World world;

// The calls of CancelStalled of the fake cameras, by the thread that made them. In the session the one caller is the watchdog of the run: a thread
// of its own that calls it on a timer for as long as Live runs. That call is a look, not a send (the core of a camera sends a Cancel to the body
// only for a call that has stalled over its limit, and does nothing otherwise), so a count of the calls says nothing; the thread that made a
// call does. A call from the thread that presses and ticks, from a lane or from a check is something a press (or what it started) sent.
std::mutex cancel_mutex;
std::map<std::thread::id, int> cancel_by_thread;
void NoteCancelCall() {
    std::lock_guard lock(cancel_mutex);
    ++cancel_by_thread[std::this_thread::get_id()];
}
std::map<std::thread::id, int> CancelsByThread() {
    std::lock_guard lock(cancel_mutex);
    return cancel_by_thread;
}
void ClearCancelCalls() {
    std::lock_guard lock(cancel_mutex);
    cancel_by_thread.clear();
}

struct FakeBackend {
    std::vector<std::string> ReadRegisteredAliases() { return {"CAM-A", "CAM-B"}; }
    std::vector<RegisteredCamera> Discover() {
        ++world.discover_calls;
        std::this_thread::sleep_for(std::chrono::milliseconds(world.discover_ms.load()));
        if (world.discover_one) return {{"CAM-A", world.body_a}};
        return {{"CAM-A", world.body_a}, {"CAM-B", world.body_b}};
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
        ++world.cameras_made;
        std::lock_guard lock(world.made_mutex);
        world.made.emplace_back(alias, id);
    }
    ~FakeCamera() { world.cameras_gone = true; }
    FakeCamera(const FakeCamera&) = delete;
    FakeCamera& operator=(const FakeCamera&) = delete;
    std::atomic<bool>& stopping;
    std::string alias;
    std::wstring id;
    std::wstring failure_status{L"映像取得・制御に失敗しました"};
    std::mutex mutex;
    std::uint64_t frames{};
    Clock::time_point first{}, last{};
    bool opened{}, start_attempted{}, stopped{}, closed{};
    std::atomic<bool> done{}, failed{};
    Pixels pixels;
    std::optional<D810LevelSample> level;
    D810LevelHistory level_history;
    std::optional<DecodedJpeg> jpeg;

    std::optional<DecodedJpeg> LatestJpeg() {
        ++world.jpeg_reads;
        std::lock_guard lock(mutex);
        return jpeg;
    }
    void CancelStalled() { NoteCancelCall(); }
    void Run() {
        opened = true;
        start_attempted = true;
        while (!stopping) {
            if ((world.frames_held || (alias == "CAM-B" && world.hold_b)) && frames > 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            {
                std::lock_guard lock(mutex);
                std::lock_guard world_lock(world.mutex);
                const auto now = Clock::now();
                if (!frames) first = now;
                last = now;
                ++frames;
                pixels = alias == "CAM-A" ? world.a : world.b;
                level = alias == "CAM-A" ? world.level_a : world.level_b;
                if (level) level_history.Add(now, *level);
                else level_history.Clear();
                jpeg = DecodedJpeg{{0xff, 0xd8, static_cast<unsigned char>(alias == "CAM-A" ? 0xA1 : 0xB2), static_cast<unsigned char>(frames & 0xFF),
                                       0xff, 0xd9},
                    frames, kFrameWidth, kFrameHeight};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        stopped = true;
        closed = true;
        done = true;
    }
};

// The stand-in of the JPEG encoder: SOI, the SHA-256 of the pixels (as text), EOI. Counts its calls.
std::atomic<int> encoder_calls{0};
std::string PixelsSha(const LiveFramePixels& p) {
    std::vector<unsigned char> all;
    for (const auto v : {p.width, p.height})
        for (int s = 0; s < 32; s += 8) all.push_back(static_cast<unsigned char>((v >> s) & 0xFF));
    all.insert(all.end(), p.bytes.begin(), p.bytes.end());
    return m2::FixedCompositeBytesSha256(all);
}
std::vector<std::uint8_t> FakeEncoder(const LiveFramePixels& p) {
    ++encoder_calls;
    if (world.cameras_gone) ++world.encoder_after_gone;
    bool counted = false;
    for (const auto limit = Clock::now() + std::chrono::seconds(60); world.encoder_held;) {
        if (!counted) {
            ++world.encoder_blocked;
            counted = true;
        }
        if (Clock::now() >= limit) {
            world.encoder_hold_expired = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (const int delay = world.encoder_delay_ms.load(); delay > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    if (world.cameras_gone) ++world.encoder_after_gone;
    std::vector<std::uint8_t> out{0xFF, 0xD8};
    const auto sha = PixelsSha(p);
    out.insert(out.end(), sha.begin(), sha.end());
    out.push_back(0xFF);
    out.push_back(0xD9);
    return out;
}
std::string ShaOfFakeJpeg(const std::vector<std::uint8_t>& jpeg) {
    if (jpeg.size() != 68) return {};
    return std::string(jpeg.begin() + 2, jpeg.begin() + 66);
}

// ---------------------------------------------------------------------------------------------------------------------
// The settings folders: a condition v3 made by the development tool (as in the live composite test).
// ---------------------------------------------------------------------------------------------------------------------
fs::path profile_path;
const auto kNow = std::chrono::system_clock::time_point{std::chrono::seconds{1800000000}};
const m2::FixedCompositeSha256 kHash = [](const std::vector<unsigned char>& bytes) { return m2::FixedCompositeBytesSha256(bytes); };
// `live`: the condition has registration.live (the limits of the live view are the capture's, a value of these tests), so that a host that has the
// entrance of the estimate estimates; otherwise live is null, as the stage 2 scenes have always had it.
std::string Policy(bool live = false) {
    const std::string limits = "{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":3,\"maximumPredictionSigmaPx\":0.5,\"maximumResidualRmsPx\":0.75,"
        "\"maximumResidualP95Px\":1.5,\"maximumBinBiasPx\":0.4,\"convergencePx\":0.05,\"startAgreementPx\":0.25}";
    return std::string("{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":5,"
        "\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3},"
        "\"limits\":") + limits + ","
        "\"geometry\":{\"omegaMarginPx\":2,\"guardPx\":72,\"bandHalfWidthPx\":96},\"surfaceEnvelope\":{\"heightMm\":10,\"tiltDeg\":4},"
        "\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":{\"maxLiftMm\":1},\"live\":" +
        (live ? "{\"limits\":" + limits + "}" : std::string("null")) + "},"
        "\"seamGate\":{\"limitPx\":1,\"guardBandPx\":8},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}";
}
constexpr const char* kRotated = "{\"schema\":\"a0.wpd-mount-orientation.v1\",\"mountOrientation\":\"rotated-180\"}";
int folder_serial = 0;
fs::path NewFolder(const std::string& name) {
    const auto root = TempParent() / ("a0-agent-agree-" + name + "-" + std::to_string(++folder_serial) + "-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    return root;
}
// The one place where these tests make a condition file: the development tool's writers (fixed_composite_tool_v2.hpp, _v3.hpp), which reach
// the condition writer library. The Agent reads conditions and writes none.
struct ToolCondition {
    bool made{};
    fs::path profile_file;
    std::string message;
};
using ToolConditionRequest = std::variant<FixedConditionV3Request, FixedConditionV2Request>;
ToolCondition MakeToolCondition(const ToolConditionRequest& request) {
    return std::visit([](const auto& one) {
        ToolCondition result;
        if constexpr (std::is_same_v<std::decay_t<decltype(one)>, FixedConditionV3Request>) {
            const auto made = MakeFixedCompositeConditionV3File(one, kHash, kNow);
            result.made = made.made;
            result.profile_file = made.profile_file;
            result.message = made.message;
        } else {
            const auto made = MakeFixedCompositeConditionV2File(one, kHash, kNow);
            result.made = made.made;
            result.profile_file = made.profile_file;
            result.message = made.message;
        }
        return result;
    }, request);
}
// A condition v3 of the shared profile in `root`, with the registration policy and, when `rotated`, the mount turned. `live`: see Policy.
void MakeConditionV3In(const fs::path& root, bool rotated, std::array<long long, 4> region, bool live = false) {
    WriteAll(root / "wpd-registration-policy.json", Policy(live));
    if (rotated) WriteAll(root / kMountOrientationSettingsName, kRotated);
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::created;
    request.profile = profile_path;
    request.region_um = region;
    request.dpi = 1016;
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeToolCondition(request);
    Expect(made.made, "the tool made the condition v3: " + made.message);
    Expect(!made.profile_file.empty() && made.profile_file.parent_path() == root, "the profile copy is in the settings folder");
}
fs::path MakeSettings(const std::string& name, bool rotated, std::array<long long, 4> region, bool live = false) {
    const auto root = NewFolder(name);
    MakeConditionV3In(root, rotated, region, live);
    return root;
}
// The profile copy of a settings folder made by MakeSettings (the one file whose name the condition holds; found by trying each file).
fs::path ProfileCopyOf(const fs::path& root) {
    for (const auto& entry : fs::directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        const auto text = ReadAll(entry.path());
        if (text == ReadAll(profile_path)) return entry.path();
    }
    return {};
}
const std::array<long long, 4> kRegion{580000, 100000, 598000, 108000};
const std::array<long long, 4> kOtherRegion{581000, 100000, 597000, 108000};
// A copy of the files of one settings folder in another (the second is made if it is not there).
void CopyFolder(const fs::path& from, const fs::path& to) {
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(from)) fs::copy(entry.path(), to / entry.path().filename(), fs::copy_options::recursive | fs::copy_options::overwrite_existing);
}
void RemoveAll(const fs::path& path) {
    std::error_code ignored;
    fs::remove_all(path, ignored);
}

// The picture that the development preview's functions draw from the same frames with the condition's own plan (the reference).
// `maps` is a synthetic S to draw with, or null for the build's own S (LiveViewMapsFor, as the window).
LiveCompositeFrame ReferenceFrame(const fs::path& folder, m2::MountOrientation mount, const LiveViewMaps* maps) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    const auto reduced = ReduceLivePair(a, b, mount);
    const auto choice = ChooseLiveComposite(source, mount, reduced.a.width, reduced.a.height, maps);
    if (choice.mode != PreviewCMode::fixed_composite) return {};
    return DrawLiveComposite(choice, reduced.a, reduced.b);
}
LiveFramePixels ReferencePicture(const fs::path& folder, m2::MountOrientation mount, const LiveViewMaps* maps) {
    return ReferenceFrame(folder, mount, maps).pixels;
}
// The picture that the preview's shared drawing function makes of the two frames of the world with a given plan (the plan's table and seam, as
// the merge loop of the window draws them). Nothing here chooses a plan: the plan is the one that is given.
LiveFramePixels PictureOfPlan(const FixedPreviewPlan& plan, m2::MountOrientation mount) {
    LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    const auto reduced = ReduceLivePair(a, b, mount);
    FixedPreviewChoice choice;
    choice.mode = PreviewCMode::fixed_composite;
    choice.plan = plan;
    const auto frame = DrawLiveComposite(choice, reduced.a, reduced.b);
    return frame.outcome == LiveCompositeOutcome::drawn ? frame.pixels : LiveFramePixels{};
}
std::string ReferenceSha(const fs::path& folder, m2::MountOrientation mount, const LiveViewMaps* maps) {
    const auto picture = ReferencePicture(folder, mount, maps);
    return picture.bytes.empty() ? std::string("not-drawn") : PixelsSha(picture);
}

// ---------------------------------------------------------------------------------------------------------------------
// The host: the real stage 2 session behind the real stage 2 dispatcher.
// ---------------------------------------------------------------------------------------------------------------------
using Session = WpdCameraAgentV2Session<FakeCamera, FakeBackend>;
// The longest a held check waits (a scene releases it long before; see World::check_held).
constexpr auto kCheckHoldLimit = std::chrono::seconds(60);
using Dispatcher = WpdCameraAgentV2Dispatcher<Session>;
const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};

struct Agent {
    Session session;
    Dispatcher dispatcher;
    explicit Agent(WpdAgentStage2Boundaries boundaries)
        : session(std::move(boundaries)), dispatcher(session, 4242, [] { return true; }, [](std::string_view line) { Log(std::string(line)); }) {}
    ~Agent() { (void)dispatcher.Shutdown(); }
};
WpdAgentStage2Boundaries Boundaries(const fs::path& folder, std::optional<LiveViewMaps> maps = std::nullopt) {
    WpdAgentStage2Boundaries boundaries;
    boundaries.settings_folder = folder;
    boundaries.encoder = FakeEncoder;
    boundaries.view_maps = std::move(maps);
    boundaries.hash = kHash;
    boundaries.check_hold = [] {
        ++world.checks_entered;
        if (world.cameras_gone) ++world.checks_after_gone;
        const auto limit = Clock::now() + kCheckHoldLimit;
        while (world.check_held) {
            if (Clock::now() >= limit) {
                world.check_hold_expired = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };
    return boundaries;
}

int request_serial = 0, press_serial = 0;
std::string NextId() { return "req-" + std::to_string(++request_serial); }
std::string NextPressId() {
    std::ostringstream s;
    s << std::hex;
    s.width(32);
    s.fill('0');
    s << ++press_serial;
    return s.str();
}
std::vector<std::string> answers_seen;   // every answer, for the search of what must not leave the Agent

struct Exchange {
    std::string raw;
    WpdAgentV2ResponseParse parse;
};
Exchange Send(Agent& agent, const WpdAgentV2Request& request, const WpdAgentV2ResponseExpectation& expectation) {
    Exchange exchange;
    exchange.raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    answers_seen.push_back(exchange.raw);
    exchange.parse = ParseWpdAgentV2Response(exchange.raw, expectation);
    if (!exchange.parse.ok) Expect(false, "the answer is read by the client's reader: " + exchange.parse.violation);
    return exchange;
}
std::optional<WpdAgentV2HelloPayload> Hello(Agent& agent, std::string* raw = nullptr) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Hello;
    const auto exchange = Send(agent, request, WpdAgentV2ResponseExpectation::ForHello(request.request_id, kAliases));
    if (raw) *raw = exchange.raw;
    if (const auto* hello = std::get_if<WpdAgentV2HelloPayload>(&exchange.parse.response.payload)) return *hello;
    return std::nullopt;
}
WpdAgentV2StatePayload State(Agent& agent, std::string* raw = nullptr) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::State;
    const auto exchange = Send(agent, request, WpdAgentV2ResponseExpectation::ForState(request.request_id, kAliases));
    if (raw) *raw = exchange.raw;
    if (const auto* state = std::get_if<WpdAgentV2StatePayload>(&exchange.parse.response.payload)) return *state;
    Expect(false, "a state answer");
    return {};
}
// The result code of a press.
std::string Press(Agent& agent, WpdAgentV2Press press, std::string alias = {},
    WpdAgentV2Direction direction = WpdAgentV2Direction::Left, WpdAgentV2StepSize size = WpdAgentV2StepSize::Coarse,
    std::uint32_t seen_serial = 0, std::string press_id = {}) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Press;
    request.press = press;
    request.press_id = press_id.empty() ? NextPressId() : press_id;
    request.camera_alias = std::move(alias);
    request.direction = direction;
    request.size = size;
    request.seen_serial = seen_serial;
    WpdAgentV2PressPayload sent;
    sent.press = press;
    sent.press_id = request.press_id;
    sent.camera_alias = request.camera_alias;
    sent.direction = direction;
    sent.size = size;
    sent.seen_serial = seen_serial;
    const auto raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    answers_seen.push_back(raw);
    auto parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForPress(request.request_id, sent));
    if (!parse.ok) parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForRefusal(request.request_id));
    Expect(parse.ok, "a press answer is read by the client's reader");
    return parse.response.result_code;
}
std::optional<WpdAgentV2CompositeFramePayload> CompositeFrame(Agent& agent, std::string* code = nullptr) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::CompositeFrame;
    const auto raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    auto parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForCompositeFrame(request.request_id));
    if (!parse.ok) parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForRefusal(request.request_id));
    Expect(parse.ok, "a compositeFrame answer is read by the client's reader");
    if (code) *code = parse.response.result_code;
    if (const auto* picture = std::get_if<WpdAgentV2CompositeFramePayload>(&parse.response.payload)) return *picture;
    return std::nullopt;
}

// The wait is by rounds (a tick and a look, and a short sleep between them), never by one fixed sleep.
template <class Predicate>
bool PumpUntil(Agent& agent, Predicate&& predicate, int timeout_ms = 60000) {
    const auto limit = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < limit) {
        agent.dispatcher.Tick();
        if (predicate()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}
const WpdAgentV2CompositeRow* Row(const WpdAgentV2StatePayload& state, const std::string& kind) {
    for (const auto& row : state.composite.rows) if (row.kind == kind) return &row;
    return nullptr;
}
std::string RowText(const WpdAgentV2StatePayload& state, const std::string& kind) {
    const auto* row = Row(state, kind);
    return row ? row->text : std::string("<none>");
}
bool StepAllowed(const WpdAgentV2StatePayload& state) { return state.presses.size() == 3 && state.presses[2].allowed; }
std::string StepReason(const WpdAgentV2StatePayload& state) { return state.presses.size() == 3 ? state.presses[2].reason : std::string(); }
std::string HandNotice(const WpdAgentV2StatePayload& state) { return RowText(state, "handNotice"); }

// Starts Live and waits until a picture of P is out. Returns it.
std::optional<WpdAgentV2CompositeFramePayload> StartAndDraw(Agent& agent) {
    Expect(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted");
    std::optional<WpdAgentV2CompositeFramePayload> picture;
    const bool drawn = PumpUntil(agent, [&] {
        picture = CompositeFrame(agent);
        return picture && picture->placement_serial == State(agent).placement.serial;
    });
    if (!drawn) {
        const auto state = State(agent);
        std::string rows;
        for (const auto& row : state.composite.rows) rows += " [" + row.kind + "] " + row.text;
        Expect(false, "a picture of P is drawn after StartLive: status=" + std::string(WpdAgentV2CompositeStatusName(state.composite.status)) +
            " serial=" + std::to_string(state.placement.serial) + " picture=" + (picture ? std::to_string(picture->placement_serial) : std::string("none")) + rows);
    }
    return picture;
}
void StopAndWait(Agent& agent) {
    Expect(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted", "StopLive is accepted");
    Expect(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }), "Live stops and StartLive is allowed again");
}
// Waits until P's serial is `serial` and the picture on the pipe was drawn with it and the hand lane has nothing left to do.
bool SettledAt(Agent& agent, std::uint32_t serial) {
    return PumpUntil(agent, [&] {
        const auto state = State(agent);
        const auto picture = CompositeFrame(agent);
        return !agent.session.HandBusy() && state.placement.serial == serial && picture && picture->placement_serial == serial;
    });
}
// Waits until the hand lane is quiet and the picture on the pipe was drawn with the P that is now (whatever its serial). Returns the serial.
std::optional<std::uint32_t> SettledNow(Agent& agent) {
    std::optional<std::uint32_t> serial;
    const bool ok = PumpUntil(agent, [&] {
        const auto state = State(agent);
        const auto picture = CompositeFrame(agent);
        if (agent.session.HandBusy() || !picture || picture->placement_serial != state.placement.serial) return false;
        serial = state.placement.serial;
        return true;
    }, 30000);
    return ok ? serial : std::nullopt;
}
std::string Step(Agent& agent, WpdAgentV2Direction direction, std::uint32_t seen, WpdAgentV2StepSize size = WpdAgentV2StepSize::Coarse) {
    return Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", direction, size, seen);
}

// ---------------------------------------------------------------------------------------------------------------------
// What a press may send to a body: nothing, from any thread.
// ---------------------------------------------------------------------------------------------------------------------
// The calls of the fake world that reach a body are Discover of the backend (the starter thread of a StartLive), the making of a camera, and
// CancelStalled of a camera. The first two are counted in the world; CancelStalled is called by the watchdog of the run on a timer, so it is
// told apart by the thread (see CancelsByThread): the watchdog's thread is learned while Live runs and nothing is pressed, and a call from any
// other thread is a send.
//
// Made after StartAndDraw and before the presses under test; Verify is called after them.
class BodyWatch {
public:
    explicit BodyWatch(Agent& agent) : discovered_(world.discover_calls), made_(world.cameras_made) {
        ClearCancelCalls();
        const bool looked = PumpUntil(agent, [&] { return !CancelsByThread().empty(); }, 10000);
        Expect(looked, "the watchdog of the run calls CancelStalled while Live runs");
        const auto seen = CancelsByThread();
        Expect(seen.size() <= 1, "one thread alone calls CancelStalled before a press: " + std::to_string(seen.size()) + " threads");
        Expect(seen.find(std::this_thread::get_id()) == seen.end(), "the thread that presses and ticks does not call CancelStalled");
        if (!seen.empty()) {
            watchdog_ = seen.begin()->first;
            calls_ = seen.begin()->second;
        }
    }
    BodyWatch(const BodyWatch&) = delete;
    BodyWatch& operator=(const BodyWatch&) = delete;

    // The calls of the watchdog's thread so far (0 when it was not learned).
    int WatchdogCalls() const {
        if (!watchdog_) return 0;
        const auto seen = CancelsByThread();
        const auto found = seen.find(*watchdog_);
        return found == seen.end() ? 0 : found->second;
    }

    // After the presses: the watchdog went on looking (so the check is not blind), no other thread called CancelStalled, and no body was looked
    // for and no camera was made.
    void Verify(Agent& agent, const std::string& what) {
        const bool went_on = PumpUntil(agent, [&] { return WatchdogCalls() > calls_; }, 10000);
        Expect(went_on, what + ": the watchdog went on calling CancelStalled during the presses");
        for (const auto& [id, count] : CancelsByThread()) {
            if (watchdog_ && id == *watchdog_) continue;
            Expect(false, what + ": CancelStalled was called " + std::to_string(count) + " times from a thread other than the watchdog's");
        }
        Expect(world.discover_calls == discovered_, what + ": no body was looked for");
        Expect(world.cameras_made == made_, what + ": no camera was made");
    }

private:
    std::optional<std::thread::id> watchdog_;
    int calls_{0};
    int discovered_{0}, made_{0};
};

// ---- Bits of numbers ----
std::uint64_t BitsOf(double value) {
    std::uint64_t bits{};
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}
bool SamePoseBits(const a0::m2::experimental::content_registration::PoseParameters& a,
    const a0::m2::experimental::content_registration::PoseParameters& b) {
    return BitsOf(a.rx_deg) == BitsOf(b.rx_deg) && BitsOf(a.ry_deg) == BitsOf(b.ry_deg) && BitsOf(a.rz_deg) == BitsOf(b.rz_deg) &&
        BitsOf(a.tx_mm) == BitsOf(b.tx_mm) && BitsOf(a.ty_mm) == BitsOf(b.ty_mm) && BitsOf(a.tz_percent) == BitsOf(b.tz_percent);
}
bool SameSurfaceBits(const m2::SurfacePlane& a, const m2::SurfacePlane& b) {
    return BitsOf(a.h0_mm) == BitsOf(b.h0_mm) && BitsOf(a.slope_x) == BitsOf(b.slope_x) && BitsOf(a.slope_y) == BitsOf(b.slope_y);
}
bool SameMappingBits(const m2::RegisteredMapping& a, const m2::RegisteredMapping& b) {
    return SamePoseBits(a.pose, b.pose) && SameSurfaceBits(a.surface, b.surface) && a.parallax.has_value() == b.parallax.has_value();
}

// ---- Sources read as files ----
std::string StripComments(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text.compare(i, 2, "//") == 0) {
            while (i < text.size() && text[i] != '\n') ++i;
            if (i < text.size()) out += '\n';
            continue;
        }
        if (text.compare(i, 2, "/*") == 0) {
            const auto end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 1;
            continue;
        }
        out += text[i];
    }
    return out;
}
std::size_t Count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}
std::string Source(const fs::path& root, const std::string& relative) {
    const auto text = ReadAll(root / relative);
    Expect(!text.empty(), "the source is read: " + relative);
    return StripComments(text);
}
// ---------------------------------------------------------------------------------------------------------------------
// The estimate of the live C (#437) for the scenes that estimate: an entrance of the tests stands in for the estimate (the Agent's main gives
// the real one; these tests link no estimator, see MapOfThisExecutable of agent_stage2_host_tests.cpp). Its n-th call answers one usable
// position: the job's base pose moved by n times kScriptedStepMm along x, with a level surface, so that every estimate is told apart from the
// ones before it. It records why each job ran. While `held`, a call waits inside, as an
// estimate that takes a while, until it is released or the worker is stopped; a stopped call answers as the estimate does (the reason "stopped").
using Pose = a0::m2::experimental::content_registration::PoseParameters;
constexpr double kScriptedStepMm = 0.05;
struct ScriptedEstimate {
    std::atomic<int> calls{0};
    std::atomic<bool> held{false}, hold_expired{false};
    std::mutex mutex;
    std::vector<std::optional<LiveFullReason>> reasons;
    std::optional<LiveFullReason> Reason(int call) {
        std::lock_guard lock(mutex);
        if (call < 1 || static_cast<std::size_t>(call) > reasons.size()) return std::nullopt;
        return reasons[static_cast<std::size_t>(call) - 1];
    }
};
LiveEstimatorEntrance ScriptedEntrance(const std::shared_ptr<ScriptedEstimate>& script) {
    return [script](const LiveEstimatorInputs& in) {
        LiveEstimateOutcome outcome;
        int call = 0;
        {
            std::lock_guard lock(script->mutex);
            script->reasons.push_back(in.job ? in.job->full_reason : std::optional<LiveFullReason>{});
            call = ++script->calls;
        }
        const auto limit = Clock::now() + kCheckHoldLimit;
        while (script->held) {
            if (in.stop && in.stop()) {
                outcome.reasons.emplace_back(kLiveEstimateStoppedReason);
                return outcome;
            }
            if (Clock::now() >= limit) {
                script->hold_expired = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        if (!in.job) {
            outcome.reasons.emplace_back("no-job");
            return outcome;
        }
        outcome.usable = true;
        outcome.pose = in.job->base_pose;
        outcome.pose.tx_mm += kScriptedStepMm * call;
        return outcome;
    };
}
// The position that the n-th call answers for a condition of base pose `base`.
m2::RegisteredMapping ScriptedMapping(const Pose& base, int call) {
    m2::RegisteredMapping mapping{base, {}, std::nullopt};
    mapping.pose.tx_mm += kScriptedStepMm * call;
    return mapping;
}
Pose BasePoseOf(const fs::path& folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    Expect(source.loaded_v3.has_value() && source.loaded_v3->condition.registration.live.has_value(), "the condition has registration.live");
    return source.loaded_v3 ? source.loaded_v3->condition.base_pose : Pose{};
}
WpdAgentStage2Boundaries EstimateBoundaries(const fs::path& folder, const std::shared_ptr<ScriptedEstimate>& script) {
    auto boundaries = Boundaries(folder);
    boundaries.live_estimate = ScriptedEntrance(script);
    return boundaries;
}
}  // namespace
