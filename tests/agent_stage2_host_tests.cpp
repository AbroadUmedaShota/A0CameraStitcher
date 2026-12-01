// The lanes of the stage 2 Camera Agent, driven without a camera through the real stage 2 dispatcher (wpd_camera_agent_v2_dispatcher.hpp) and
// the real stage 2 session (wpd_camera_agent_v2_session.hpp), which keeps the real stage 1 session underneath it. Only the outside is replaced:
// the cameras (fake workers that publish 640 x 424 frames), the backend of the registered bodies, the settings folder (a temporary folder with a
// condition v3 made by the development tool from the shared rig profile fixture), the JPEG encoder (a stand-in that writes the SHA-256 of the
// pixels between SOI and EOI) and, for the synthetic S, the maps of the live view. Every answer is read back with the strict reader of the
// client (wpd_camera_agent_v2_response_reader.hpp).
//
// Fixed here:
//  - hello and state before Live: stage 2, the size table, the composite unavailable with its rows, no position, no step allowed;
//  - an accepted StartLive reads the condition and draws C only with the plan baked for P; the picture is the one the development preview's
//    functions draw from the same frames, with the nominal S and with a synthetic S, in both mount orientations; the JPEG has C's size;
//  - P and its serial go on across sessions (the same condition keeps them; another condition puts P back to the condition and adds one);
//  - a condition that is absent, damaged or of another kind is said with a fixed sentence; the text of an exception and the folder never reach
//    the pipe or the log, and a log line carries no whole SHA-256;
//  - the press id ledger: a full table of control presses refuses a StartLive and still judges a StopLive;
//  - where the settings folder and the condition file are named (the expressions, counted per file, in the Agent's lanes and in the window);
//    the dispatcher judges a press through WpdAgentV2JudgePress only; the Agent's main reads none of the stage 2 headers yet.
// Argument 1 is the repository root, argument 2 the shared rig profile v2 fixture folder.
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
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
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
    // What the fake world counts: the bodies looked for, the cameras made, the frames read from memory. And a switch that holds the frames
    // where they are (the cameras keep running but publish nothing new).
    std::atomic<int> discover_calls{0}, cameras_made{0}, jpeg_reads{0};
    std::atomic<bool> frames_held{false};
    // Camera B alone holds its frame (A goes on); the backend finds one body only.
    std::atomic<bool> frames_held_b{false}, discover_one{false};
    // The check of a hand step can be held inside the gate (the session's test boundary): while `check_held`, a check that entered waits.
    std::atomic<bool> check_held{false};
    std::atomic<int> checks_entered{0};
    // A camera was destroyed (its worker ended and the session let it go), and what ran after that: the encoder of C (an encoder may be made
    // slow, so that a picture is being made when the ending begins) and the checks of a hand step.
    std::atomic<bool> cameras_gone{false};
    std::atomic<int> encoder_delay_ms{0}, encoder_after_gone{0}, checks_after_gone{0};
};
World world;

struct FakeBackend {
    std::vector<std::string> ReadRegisteredAliases() { return {"CAM-A", "CAM-B"}; }
    std::vector<RegisteredCamera> Discover() {
        ++world.discover_calls;
        std::this_thread::sleep_for(std::chrono::milliseconds(world.discover_ms.load()));
        if (world.discover_one) return {{"CAM-A", L"body-a"}};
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
        ++world.cameras_made;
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
    void CancelStalled() {}
    void Run() {
        opened = true;
        start_attempted = true;
        while (!stopping) {
            if ((world.frames_held || (world.frames_held_b && alias == "CAM-B")) && frames > 0) {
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

// The stand-in of the JPEG encoder: SOI, the size, the SHA-256 of the pixels (as text), EOI. Counts its calls.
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
std::string Policy() {
    return std::string("{\"schema\":\"a0.wpd-registration-policy.v1\",\"registration\":{\"envelope\":{\"positionMm\":5,"
        "\"rotationDeg\":1.5,\"tiltDeg\":2.5,\"heightPercent\":3},"
        "\"limits\":{\"brownLoweAlpha\":8,\"brownLoweBeta\":0.3,\"minimumUniqueBlocks\":3,\"maximumPredictionSigmaPx\":0.5,\"maximumResidualRmsPx\":0.75,"
        "\"maximumResidualP95Px\":1.5,\"maximumBinBiasPx\":0.4,\"convergencePx\":0.05,\"startAgreementPx\":0.25},"
        "\"geometry\":{\"omegaMarginPx\":2,\"guardPx\":72,\"bandHalfWidthPx\":96},\"surfaceEnvelope\":{\"heightMm\":10,\"tiltDeg\":4},"
        "\"applyBeyondEnvelope\":true,\"surfaceScaleWarnPercent\":null,\"parallax\":{\"maxLiftMm\":1},\"live\":null},"
        "\"seamGate\":{\"limitPx\":1,\"guardBandPx\":8},\"revisionRules\":{\"manualAdjustmentMaxSeamPx\":null}}");
}
constexpr const char* kRotated = "{\"schema\":\"a0.wpd-mount-orientation.v1\",\"mountOrientation\":\"rotated-180\"}";
int folder_serial = 0;
fs::path NewFolder(const std::string& name) {
    const auto root = TempParent() / ("a0-agent-stage2-" + name + "-" + std::to_string(++folder_serial) + "-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    return root;
}
void MakeConditionV3In(const fs::path& root, bool rotated, std::array<long long, 4> region) {
    WriteAll(root / "wpd-registration-policy.json", Policy());
    if (rotated) WriteAll(root / kMountOrientationSettingsName, kRotated);
    FixedConditionV3Request request;
    request.settings_folder = root;
    request.kind = m2::FixedCompositeRevisionKind::created;
    request.profile = profile_path;
    request.region_um = region;
    request.dpi = 1016;
    request.layer_two = m2::LayerTwoStrainDesignV3{64.0, 0.5};
    const auto made = MakeFixedCompositeConditionV3File(request, kHash, kNow);
    Expect(made.made, "the tool made the condition v3: " + made.message);
    Expect(!made.profile_file.empty() && made.profile_file.parent_path() == root, "the profile copy is in the settings folder");
}
fs::path MakeSettings(const std::string& name, bool rotated, std::array<long long, 4> region) {
    const auto root = NewFolder(name);
    MakeConditionV3In(root, rotated, region);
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

// The picture that the development preview's functions draw from the same frames with the condition's own plan (the reference).
std::string ReferenceSha(const fs::path& folder, m2::MountOrientation mount, const LiveViewMaps* maps) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    LiveFramePixels a{kFrameWidth, kFrameHeight, {}}, b{kFrameWidth, kFrameHeight, {}};
    {
        std::lock_guard lock(world.mutex);
        a.bytes.assign(world.a.bytes.begin(), world.a.bytes.end());
        b.bytes.assign(world.b.bytes.begin(), world.b.bytes.end());
    }
    const auto reduced = ReduceLivePair(a, b, mount);
    const auto choice = ChooseLiveComposite(source, mount, reduced.a.width, reduced.a.height, maps);
    if (choice.mode != PreviewCMode::fixed_composite) return "not-drawn";
    const auto frame = DrawLiveComposite(choice, reduced.a, reduced.b);
    if (frame.outcome != LiveCompositeOutcome::drawn) return "not-drawn";
    return PixelsSha(frame.pixels);
}

// ---------------------------------------------------------------------------------------------------------------------
// The host: the real stage 2 session behind the real stage 2 dispatcher.
// ---------------------------------------------------------------------------------------------------------------------
using Session = WpdCameraAgentV2Session<FakeCamera, FakeBackend>;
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
        while (world.check_held) std::this_thread::sleep_for(std::chrono::milliseconds(2));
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
std::optional<WpdAgentV2HelloPayload> Hello(Agent& agent) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Hello;
    const auto exchange = Send(agent, request, WpdAgentV2ResponseExpectation::ForHello(request.request_id, kAliases));
    if (const auto* hello = std::get_if<WpdAgentV2HelloPayload>(&exchange.parse.response.payload)) return *hello;
    return std::nullopt;
}
WpdAgentV2StatePayload State(Agent& agent) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::State;
    const auto exchange = Send(agent, request, WpdAgentV2ResponseExpectation::ForState(request.request_id, kAliases));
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

// ---------------------------------------------------------------------------------------------------------------------
// The scenes.
// ---------------------------------------------------------------------------------------------------------------------
void BeforeLive(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    const auto hello = Hello(agent);
    CHECK(hello.has_value());
    if (hello) {
        CHECK(hello->stage == 2);
        CHECK(hello->cameras == kAliases);
        CHECK(hello->movable_cameras == std::vector<std::string>{"CAM-B"});
        CHECK(hello->sizes.size() == 2 && hello->sizes[0].text == "細かい（4 px・0.05°）" && hello->sizes[1].text == "粗い（12 px・0.20°）");
    }
    const auto state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Unavailable && state.composite.frame_number == 0);
    CHECK(state.composite.rows.size() == 2 && state.composite.rows[0].kind == "unconfirmed" && RowText(state, "status") == kAgentCompositeLiveStoppedText);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial == 0);
    CHECK(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNotLive);
    CHECK(state.level.size() == 2 && state.level[0].mark == WpdAgentV2LevelMark::None && state.level[0].text == kLevelNoneText);
    // Before a condition is read the words say the place, not the side.
    CHECK(state.level[0].position == "1 台目のカメラ" && state.step_cameras.size() == 1 && state.step_cameras[0].text == "2 台目の映像");
    std::string code;
    CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
}


// The bodies take a while to be found: the ticks that come meanwhile do not stop the lanes of the session that is starting.
void StartWhileTheBodiesAreLookedFor(const fs::path& folder) {
    world.discover_ms = 600;
    {
        Agent agent(Boundaries(folder));
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
        // While the bodies are looked for, the band says that C is waited for, not that Live is stopped.
        const auto state = State(agent);
        CHECK(state.cameras.size() == 2 && state.cameras[0].state == WpdAgentCameraState::Starting && state.cameras[0].frame_count == 0);
        CHECK(RowText(state, "status") == AgentCompositeWaitingText());
        CHECK(agent.session.LanesRunning());
        std::optional<WpdAgentV2CompositeFramePayload> picture;
        CHECK(PumpUntil(agent, [&] {
            picture = CompositeFrame(agent);
            return picture && picture->placement_serial == State(agent).placement.serial;
        }));
    }
    world.discover_ms = 0;
}

// The other way: the lanes stop when the start ends without a session (one body found), and when StopLive comes while the bodies are looked
// for.
void LanesStopWhenTheStartEnds(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    world.discover_one = true;
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return State(agent).cameras[0].state == WpdAgentCameraState::Failed; }, 10000));
    CHECK(PumpUntil(agent, [&] { return !agent.session.LanesRunning(); }, 5000));
    world.discover_one = false;
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");   // the acknowledgement of the failure
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }, 5000));
    world.discover_ms = 600;
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(agent.session.LanesRunning());
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return !agent.session.LanesRunning(); }, 5000));
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }, 10000));
    world.discover_ms = 0;
}

void FreezesTheDrawnPairBeforeStill(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    const auto drawn = StartAndDraw(agent);
    CHECK(drawn.has_value());
    if (!drawn) return;
    const auto serial = drawn->placement_serial;
    CHECK(agent.session.CanFreezeStillView());
    CHECK(!agent.session.FreezeStillView(serial+1));
    auto view = agent.session.FreezeStillView(serial);
    CHECK(view && view->grant && view->grant->serial==serial && view->ids[0]!=view->ids[1]);
    if (!view) return;
    CHECK(agent.session.BeginStillClose());
    auto closed = Session::StillCloseProgress::waiting;
    for (const auto end = Clock::now()+std::chrono::seconds{3}; closed == Session::StillCloseProgress::waiting && Clock::now()<end;) {
        agent.dispatcher.Tick();
        closed = agent.session.PollStillClose();
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    CHECK(closed == Session::StillCloseProgress::closed);
    CHECK(!agent.session.CanFreezeStillView());
    agent.session.EndStillClose();
    if (view->runtime) view->runtime->EndCapture();
}

void DrawsWithP(const fs::path& folder, const fs::path& rotated_folder) {
    for (const bool rotated : {false, true}) {
        for (const bool synthetic : {false, true}) {
            ClearLog();
            const auto& root = rotated ? rotated_folder : folder;
            const auto mount = rotated ? m2::MountOrientation::rotated_180 : m2::MountOrientation::normal;
            const std::optional<LiveViewMaps> maps = synthetic ? std::optional<LiveViewMaps>(synthetic_live_view_maps::SyntheticD810Maps(kFrameWidth, kFrameHeight))
                                                               : std::nullopt;
            const std::string label = std::string(rotated ? "rotated" : "normal") + (synthetic ? " synthetic S" : " nominal S");
            Agent agent(Boundaries(root, maps));
            const auto picture = StartAndDraw(agent);
            Expect(picture.has_value(), "picture: " + label);
            if (!picture) continue;
            const auto state = State(agent);
            Expect(state.composite.status == WpdAgentV2CompositeStatus::Drawn && state.composite.frame_number >= picture->frame_number, "drawn: " + label);
            Expect(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1, "the condition's P, serial 1: " + label);
            Expect(picture->placement_serial == 1, "the picture says the P it was drawn with: " + label);
            // The picture is the development preview's picture of the same frames.
            const auto reference = ReferenceSha(root, mount, maps ? &*maps : nullptr);
            Expect(ShaOfFakeJpeg(picture->jpeg) == reference, "the pixels are the preview's: " + label);
            const auto last = agent.session.LastPicture();
            Expect(last && last->width == picture->width && last->height == picture->height && last->pixels.width == picture->width, "the JPEG has C's size: " + label);
            Expect(RowText(state, "position") == "位置: 校正の時のまま", "position row: " + label);
            Expect(RowText(state, "seamVideo") == AgentSeamVideoRowText(), "seamVideo row: " + label);
            const auto still = RowText(state, "seamStill");
            Expect(still == AgentSeamStillRowText(1.0, 1016) && still.find(" mm（1 px）: まだ撮影していません") != std::string::npos, "seamStill row: " + still);
            Expect(RowText(state, "viewMap") == AgentViewMapRowText(synthetic), "viewMap row: " + label);
            Expect(Row(state, "status") == nullptr, "no status row while a picture of P is out: " + label);
            Expect(state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ" && state.step_cameras[0].text == "右側の映像",
                "position words from the condition: " + label);
            Expect(LogHas(synthetic ? "live_view_map_given=1" : "live_view_map=nominal"), "the log line of S: " + label);
            Expect(LogHas("C agent_condition result=read condition_tag="), "the condition read line: " + label);
        }
    }
}

void PlacementGoesOn(const fs::path& folder) {
    // A folder of its own, whose condition is replaced below.
    const auto root = NewFolder("carry");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    CHECK(State(agent).placement.serial == 1);
    StopAndWait(agent);
    auto state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Unavailable && RowText(state, "status") == kAgentCompositeLiveStoppedText);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1);
    std::string code;
    CHECK(!CompositeFrame(agent, &code) && code == "CompositeFrameUnavailable");
    // The same condition: P and its serial stay.
    const auto again = StartAndDraw(agent);
    CHECK(again && again->placement_serial == 1 && State(agent).placement.serial == 1);
    StopAndWait(agent);
    // Another condition: P is the new condition's, and the serial goes on from where it was.
    const auto other = MakeSettings("other", false, kOtherRegion);
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(root);
    for (const auto& entry : fs::directory_iterator(other)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    const auto changed = StartAndDraw(agent);
    CHECK(changed && changed->placement_serial == 2 && State(agent).placement.serial == 2);
    CHECK(changed && ShaOfFakeJpeg(changed->jpeg) == ReferenceSha(root, m2::MountOrientation::normal, nullptr));
    fs::remove_all(other, ignored);
    fs::remove_all(root, ignored);
}

// A condition that the Agent cannot use is said with a fixed sentence; nothing of the folder or of an exception leaves the Agent.
void ConditionRefused() {
    const std::string needle = "zq7needleuser";
    struct Case {
        std::string name;
        std::function<void(const fs::path&)> write;
        AgentConditionCode code;
    };
    const std::vector<Case> cases{
        {"absent", [](const fs::path&) {}, AgentConditionCode::absent},
        {"damaged", [](const fs::path& root) { WriteAll(AgentConditionFile(root), "{\"schema\":\"a0.wpd-fixed-composite-condition.v3\",\"x\":"); },
            AgentConditionCode::invalid},
        {"mount", [](const fs::path& root) { WriteAll(root / kMountOrientationSettingsName, "{\"schema\":1}"); }, AgentConditionCode::mount_unreadable},
        {"v2",
            [](const fs::path& root) {
                WriteAll(root / kMergePolicySettingsName,
                    "{\"schema\":\"a0.wpd-merge-policy.v1\",\"rotationAutoCorrectionMaxDegrees\":2,\"scaleAutoCorrectionMaxPercent\":1}");
                FixedConditionV2Request request;
                request.profile = profile_path;
                request.settings_folder = root;
                request.region_um = kRegion;
                request.dpi = 1016;
                const auto made = MakeFixedCompositeConditionV2File(request, kHash, kNow);
                Expect(made.made, "the tool made a condition v2: " + made.message);
            },
            AgentConditionCode::not_v3},
        {"profile-absent",
            [](const fs::path& root) {
                MakeConditionV3In(root, false, kRegion);
                const auto copy = ProfileCopyOf(root);
                Expect(!copy.empty(), "the profile copy is found");
                std::error_code ignored;
                fs::remove(copy, ignored);
            },
            AgentConditionCode::profile_absent},
        {"profile-differs",
            [](const fs::path& root) {
                MakeConditionV3In(root, false, kRegion);
                const auto copy = ProfileCopyOf(root);
                Expect(!copy.empty(), "the profile copy is found");
                WriteAll(copy, ReadAll(copy) + " ");
            },
            AgentConditionCode::profile_differs},
    };
    for (const auto& c : cases) {
        ClearLog();
        answers_seen.clear();
        const auto root = NewFolder(needle + "-" + c.name);
        c.write(root);
        const auto read = ReadAgentCondition(root, kHash);
        Expect(read.code == c.code, "the code of the reading: " + c.name);
        Agent agent(Boundaries(root));
        Expect(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted", "StartLive is accepted without a condition: " + c.name);
        Expect(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000),
            "the session runs: " + c.name);
        const auto state = State(agent);
        Expect(state.composite.status == WpdAgentV2CompositeStatus::Unavailable, "no picture: " + c.name);
        Expect(RowText(state, "status") == AgentConditionText(c.code), "the fixed sentence: " + c.name);
        Expect(Row(state, "seamStill") == nullptr && Row(state, "position") == nullptr, "no row of a condition: " + c.name);
        Expect(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNoCondition, "no step without a condition: " + c.name);
        Expect(state.placement.source == WpdAgentV2PlacementSource::None, "no position: " + c.name);
        Expect(LogHas("C agent_condition result=" + std::string(AgentConditionLogCode(c.code))), "the log code: " + c.name);
        StopAndWait(agent);
        for (const auto& answer : answers_seen) Expect(answer.find(needle) == std::string::npos, "the folder is not in an answer: " + c.name);
        for (const auto& line : LogCopy()) Expect(line.find(needle) == std::string::npos, "the folder is not in the log: " + c.name);
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    // A condition of the right file but not v3 is its own code (a record of v1 is refused before it is used).
    CHECK(AgentConditionText(AgentConditionCode::not_v3).find("v3") != std::string::npos);
    // Every sentence of the table is allowed text of the pipe and is fixed (not empty except for `read`).
    for (const auto& entry : kAgentConditionCodes) {
        const auto text = AgentConditionText(entry.code);
        Expect(entry.code == AgentConditionCode::read ? text.empty() : IsWpdAgentV2NonEmptyText(text), "allowed sentence: " + std::string(entry.log_code));
    }
}

// The log line form: no SHA-256 in full, the tag of eight digits.
void LogLines() {
    const std::string sha(64, 'a');
    CHECK(AgentShortHashes("C live_placement condition_sha256=" + sha + " x=1") == "C live_placement condition_sha256=aaaaaaaa x=1");
    CHECK(AgentShortHashes("short=" + std::string(63, 'b')) == "short=" + std::string(63, 'b'));
    CHECK(AgentConditionTag(sha) == "aaaaaaaa" && AgentConditionTag("xyz") == "none");
    std::vector<std::string> every;
    {
        std::lock_guard lock(log_mutex);
        every = all_log_lines;
    }
    std::size_t whole = 0;
    std::string first;
    for (const auto& line : every) {
        std::size_t run = 0, longest = 0;
        for (const char c : line) {
            run = std::isxdigit(static_cast<unsigned char>(c)) ? run + 1 : 0;
            longest = std::max(longest, run);
        }
        if (longest >= 64 && whole++ == 0) first = line.substr(0, 80);
    }
    Expect(whole == 0, "no whole SHA-256 in any log line of the run (" + std::to_string(every.size()) + " lines): " + first);
    // The sweep is not empty: the lines of the condition's reading, which carry the tag of the hash, are among them.
    bool tagged = false;
    for (const auto& line : every) tagged = tagged || line.find("C agent_condition result=read condition_tag=") != std::string::npos;
    Expect(every.empty() || tagged, "the sweep holds the lines of the sessions");
}

// The press id ledger behind the real session: a full table of the control presses refuses a StartLive and still judges a StopLive.
void ControlLedger(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    // 1,023 more control presses: StartLive while Live runs is not allowed, and its id is remembered.
    int refused = 0;
    for (std::size_t index = 1; index < kWpdAgentV2ControlLedgerCapacity; ++index) {
        if (Press(agent, WpdAgentV2Press::StartLive) == "PressNotAllowed") ++refused;
    }
    CHECK(refused == static_cast<int>(kWpdAgentV2ControlLedgerCapacity) - 1);
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressIdTableFull");
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(LogHas("agent_press_ledger=control-full press=StopLive remembered=0"));
    CHECK(PumpUntil(agent, [&] { return State(agent).composite.status == WpdAgentV2CompositeStatus::Unavailable; }, 10000));
    // A repeated id is refused whatever it carried.
    const auto id = NextPressId();
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Left, WpdAgentV2StepSize::Fine, 0, id) == "CameraNotMovable");
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", WpdAgentV2Direction::Left, WpdAgentV2StepSize::Fine, 0, id) == "PressAlreadySeen");
    // The ending stops the lanes and the workers.
    CHECK(agent.dispatcher.Shutdown());
    CHECK(LogHas("agent_shutdown=closed"));
}

std::string HandNotice(const WpdAgentV2StatePayload& state) { return RowText(state, "handNotice"); }
// Waits until P's serial is `serial` and the picture on the pipe was drawn with it.
bool SettledAt(Agent& agent, std::uint32_t serial) {
    return PumpUntil(agent, [&] {
        const auto state = State(agent);
        const auto picture = CompositeFrame(agent);
        return state.placement.serial == serial && picture && picture->placement_serial == serial;
    });
}
std::string Step(Agent& agent, WpdAgentV2Direction direction, std::uint32_t seen, WpdAgentV2StepSize size = WpdAgentV2StepSize::Coarse) {
    return Press(agent, WpdAgentV2Press::StepPosition, "CAM-B", direction, size, seen);
}

void HandSteps(const fs::path& folder) {
    ClearLog();
    const auto root = NewFolder("hand");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    // Before Live: not allowed (the press is judged by the session's rule, after the ledger and the reference camera).
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressNotAllowed");
    CHECK(Press(agent, WpdAgentV2Press::StepPosition, "CAM-A", WpdAgentV2Direction::Right, WpdAgentV2StepSize::Coarse, 0) == "CameraNotMovable");
    CHECK(StartAndDraw(agent).has_value());
    auto state = State(agent);
    CHECK(StepAllowed(state) && state.placement.serial == 1);
    // One press, against the picture on the screen: P moves by hand, the picture follows, and the row says the amounts.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 1) == "PressAccepted");
    CHECK(SettledAt(agent, 2));
    state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::Manual);
    const auto one = LiveHandCountsOf(LiveHandButton::right, false);
    CHECK(RowText(state, "position") == "位置: 手で直した位置（" + LiveHandMovesText(one) + "。手で直す前の位置から）");
    // The picture is drawn with the plan baked for the new P (the runtime's), not with the condition's.
    const auto runtime = agent.session.PositionRuntime();
    CHECK(runtime && runtime->Status().placement.hand_entered && runtime->Status().placement.hand_entered->seam_dx == one.seam_dx);
    // A picture older than the last change that no hand step made: accepted on the pipe, nothing added, and the band says it.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted");
    state = State(agent);
    CHECK(state.placement.serial == 2 && HandNotice(state) == LiveHandSeenSerialStaleText());
    CHECK(LogHas("refused=seen-serial-stale"));
    // A serial that P has not reached: the same sentence, another code in the log.
    CHECK(Step(agent, WpdAgentV2Direction::Right, 99) == "PressAccepted");
    CHECK(State(agent).placement.serial == 2 && LogHas("refused=seen-serial-ahead"));
    // A burst against the same picture: the presses wait and are added up (as in the window), P ends at the sum.
    for (int i = 0; i < 3; ++i) CHECK(Step(agent, WpdAgentV2Direction::Up, 2, WpdAgentV2StepSize::Fine) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] {
        const auto r = agent.session.PositionRuntime();
        const auto entered = r ? r->Status().placement.hand_entered : std::nullopt;
        const auto picture = CompositeFrame(agent);
        return entered && entered->seam_dy == 3 * LiveHandCountsOf(LiveHandButton::up, true).seam_dy && picture &&
            picture->placement_serial == State(agent).placement.serial;
    }));
    const auto after_burst = State(agent).placement.serial;
    CHECK(after_burst > 2);
    // The edge: pressing on to one side ends at the edge of the range (or where the seam would leave the overlap), which is said in the
    // development preview's words and does not move P.
    const auto refused = [](const std::string& text) { return text.rfind("範囲の端です", 0) == 0 || text.rfind("この位置では", 0) == 0; };
    std::string notice;
    std::uint32_t before_refusal = 0;
    for (int i = 0; i < 60 && !refused(notice); ++i) {
        before_refusal = State(agent).placement.serial;
        CHECK(Step(agent, WpdAgentV2Direction::Left, before_refusal) == "PressAccepted");
        PumpUntil(agent, [&] {
            const auto picture = CompositeFrame(agent);
            return !agent.session.HandBusy() && picture && picture->placement_serial == State(agent).placement.serial;
        }, 30000);
        notice = HandNotice(State(agent));
    }
    Expect(refused(notice), "the edge is said: " + notice);
    const auto after_refusal = State(agent).placement.serial;
    Expect(after_refusal == before_refusal, "a refused step does not move P: " + std::to_string(before_refusal) + " -> " + std::to_string(after_refusal));
    // Live stopped and started again with the same condition: the hand-set P stays, with its serial.
    const auto manual_serial = State(agent).placement.serial;
    StopAndWait(agent);
    CHECK(Step(agent, WpdAgentV2Direction::Left, manual_serial) == "PressNotAllowed");
    const auto again = StartAndDraw(agent);
    CHECK(again && again->placement_serial == manual_serial && State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
    // What the hand lane said in the session before is not said in this one (nothing was dropped when it began).
    CHECK(HandNotice(State(agent)) == "<none>");
    StopAndWait(agent);
    // Another condition: P is the condition's again (serial + 1), and a press made against a picture from before is refused as stale.
    const auto other = MakeSettings("hand-other", false, kOtherRegion);
    std::error_code ignored;
    fs::remove_all(root, ignored);
    fs::create_directories(root);
    for (const auto& entry : fs::directory_iterator(other)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    const auto changed = StartAndDraw(agent);
    CHECK(changed && changed->placement_serial == manual_serial + 1);
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::FixedCondition);
    CHECK(HandNotice(State(agent)) == "<none>");
    ClearLog();
    CHECK(Step(agent, WpdAgentV2Direction::Right, manual_serial) == "PressAccepted");
    state = State(agent);
    CHECK(state.placement.serial == manual_serial + 1 && HandNotice(state) == LiveHandSeenSerialStaleText() && LogHas("refused=seen-serial-stale"));
    // A press, then the ending at once: the lanes stop before the workers and nothing is left running.
    CHECK(Step(agent, WpdAgentV2Direction::Right, manual_serial + 1) == "PressAccepted");
    CHECK(agent.dispatcher.Shutdown());
    CHECK(LogHas("agent_shutdown=closed"));
    fs::remove_all(other, ignored);
    fs::remove_all(root, ignored);
}

// ---- Presses that wait while a check is held (the session's test boundary holds the check inside the gate) ----
// With P drawn: one press starts a check, which is held; two more wait behind it. Returns P's serial.
std::uint32_t HoldACheckWithTwoWaiting(Agent& agent) {
    const auto serial = State(agent).placement.serial;
    const int entered = world.checks_entered;
    world.check_held = true;
    CHECK(Step(agent, WpdAgentV2Direction::Right, serial) == "PressAccepted");
    const auto limit = Clock::now() + std::chrono::seconds(10);
    while (world.checks_entered == entered && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(world.checks_entered == entered + 1);
    for (int i = 0; i < 2; ++i) CHECK(Step(agent, WpdAgentV2Direction::Up, serial) == "PressAccepted");
    CHECK(LogHas("route=") && LogHas(" queued=2 "));
    CHECK(agent.session.HandBusy());
    return serial;
}

// StopLive while a check runs and two presses wait: the two are dropped with the development preview's sentence of a stop, in the lane's
// log line and in the Agent's own; P does not move. The next session begins with no sentence.
void PressesDroppedByTheStop(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    world.check_held = false;
    const auto lost = LiveHandQueueLostText(2, true);
    CHECK(PumpUntil(agent, [&] { return HandNotice(State(agent)) == lost; }, 30000));
    CHECK(LogHas("C ui_live_hand_presses_dropped reason=live-stopped presses=2 "));
    CHECK(LogHas("C agent_hand_lost_by_stop presses=2 "));
    CHECK(!LogHas("reason=session-begin"));
    CHECK(State(agent).placement.serial == serial);
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    // The step that the check accepted before the stop goes with P into the next session (it is drawn there); the sentence goes.
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(HandNotice(State(agent)) == "<none>");
    CHECK(SettledAt(agent, serial + 1));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
}

// StartLive comes while the check of the session before still runs and two presses wait (a tick has not taken its result yet): the session
// start waits for the check, takes the position that it accepted into the machine that the new session carries over, and drops the two with the
// development preview's sentence of a session start.
void PressesDroppedWhenASessionBegins(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    const auto serial = HoldACheckWithTwoWaiting(agent);
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(agent.session.HandBusy());
    std::thread release([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        world.check_held = false;
    });
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    release.join();
    CHECK(HandNotice(State(agent)) == LiveHandQueueLostText(2));
    CHECK(LogHas("C ui_live_hand_presses_dropped reason=session-begin presses=2 "));
    CHECK(!LogHas("agent_hand_lost_by_stop"));
    CHECK(SettledAt(agent, serial + 1));
    CHECK(State(agent).placement.source == WpdAgentV2PlacementSource::Manual);
}

// The ending while a check is held and a picture of C is being made: the ending waits for the check; the loop of C and the check end before
// the workers of the cameras are joined and the cameras go (nothing of the lanes runs after a camera went), and the ending closes.
void EndingWaitsForTheLanes(const fs::path& folder) {
    ClearLog();
    world.encoder_delay_ms = 60;
    {
        Agent agent(Boundaries(folder));
        CHECK(StartAndDraw(agent).has_value());
        world.cameras_gone = false;
        world.encoder_after_gone = 0;
        world.checks_after_gone = 0;
        (void)HoldACheckWithTwoWaiting(agent);
        std::atomic<bool> returned{false}, closed{false};
        std::thread ending([&] {
            closed = agent.dispatcher.Shutdown();
            returned = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        CHECK(!returned);   // the ending waits for the check that runs
        CHECK(!world.cameras_gone);
        world.check_held = false;
        ending.join();
        CHECK(returned && closed);
        CHECK(LogHas("agent_shutdown=closed"));
        CHECK(world.cameras_gone);
        CHECK(world.encoder_after_gone == 0 && world.checks_after_gone == 0);
    }
    world.encoder_delay_ms = 0;
    world.check_held = false;
}

// A session whose condition cannot be read, after one that could: no position and no sentence of the hand lane are carried into it, and P
// with its serial is there again for the next session that reads the same condition.
void UnreadableAfterRead(const fs::path& folder) {
    ClearLog();
    const auto root = NewFolder("unreadable-after");
    for (const auto& entry : fs::directory_iterator(folder)) fs::copy(entry.path(), root / entry.path().filename(), fs::copy_options::recursive);
    Agent agent(Boundaries(root));
    CHECK(StartAndDraw(agent).has_value());
    // A sentence of the hand lane (a picture older than P's last change that no hand step made).
    CHECK(Step(agent, WpdAgentV2Direction::Right, 0) == "PressAccepted");
    CHECK(HandNotice(State(agent)) == LiveHandSeenSerialStaleText());
    StopAndWait(agent);
    // A damaged file where the reader looks first (a folder of the v3 tool may have none there: it is removed again afterwards).
    const bool had_file = fs::exists(AgentConditionFile(root));
    const auto bytes = ReadAll(AgentConditionFile(root));
    WriteAll(AgentConditionFile(root), "{\"schema\":\"a0.wpd-fixed-composite-condition.v3\",\"x\":");
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000));
    auto state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::None && state.placement.serial == 0);
    CHECK(HandNotice(state) == "<none>");
    CHECK(RowText(state, "status") == AgentConditionText(AgentConditionCode::invalid) && Row(state, "position") == nullptr);
    CHECK(!StepAllowed(state) && StepReason(state) == kAgentStepReasonNoCondition);
    StopAndWait(agent);
    if (had_file) WriteAll(AgentConditionFile(root), bytes);
    else fs::remove(AgentConditionFile(root));
    CHECK(ReadAgentCondition(root, kHash).Read());
    const auto back = StartAndDraw(agent);
    CHECK(back && back->placement_serial == 1);
    state = State(agent);
    CHECK(state.placement.source == WpdAgentV2PlacementSource::FixedCondition && state.placement.serial == 1);
    StopAndWait(agent);
    std::error_code ignored;
    fs::remove_all(root, ignored);
}

// The table of StepPosition ids is full after 65,536 of them: a StepPosition is refused, a StopLive is still taken.
void StepLedger(const fs::path& folder) {
    ClearLog();
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    int not_movable = 0;
    for (std::size_t index = 0; index < kWpdAgentV2StepLedgerCapacity; ++index) {
        WpdAgentV2Request request;
        request.request_id = NextId();
        request.operation = WpdAgentV2Operation::Press;
        request.press = WpdAgentV2Press::StepPosition;
        request.press_id = NextPressId();
        request.camera_alias = "CAM-A";
        const auto answer = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
        if (answer.find("\"resultCode\":\"CameraNotMovable\"") != std::string::npos) ++not_movable;
    }
    CHECK(not_movable == static_cast<int>(kWpdAgentV2StepLedgerCapacity));
    CHECK(Step(agent, WpdAgentV2Direction::Right, State(agent).placement.serial) == "PressIdTableFull");
    CHECK(Press(agent, WpdAgentV2Press::StopLive) == "PressAccepted");
    CHECK(PumpUntil(agent, [&] { return State(agent).presses[0].allowed; }));
    CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
}

// The hand lane waits for a check that runs when it goes (the Agent destroys a session's lane while a check may run). The check is held; the
// lane is destroyed on another thread, which must wait; when the check is let go, the line that the check's thread writes through the host's
// log (which lives outside the lane) is there.
void LaneWaitsForItsCheck(const fs::path& folder) {
    const auto source = LoadFixedPreviewSource(AgentConditionFile(folder), kHash);
    CHECK(source.loaded_v3.has_value());
    if (!source.loaded_v3) return;
    const auto& loaded = *source.loaded_v3;
    std::atomic<bool> hold{true};
    std::atomic<int> entered{0};
    auto outside = std::make_shared<std::vector<std::string>>();
    auto outside_mutex = std::make_shared<std::mutex>();
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.live_enabled = false;
    config.condition_sha256 = loaded.file_sha256;
    config.hand_check = [&](const m2::RegisteredMapping& base, const m2::HandCounts&) {
        ++entered;
        while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        LiveHandCheck check;
        check.status = LiveHandCheck::Status::accepted;
        check.mapping = base;
        return check;
    };
    // The runtime's own line of the step throws: the step's exception reaches the check's thread, which writes through the host's log.
    config.log = [](const std::string& line) {
        if (line.find("C live_hand_step") != std::string::npos) throw std::runtime_error("the log could not be written");
    };
    auto runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    const auto choice = ChoosePreviewC(source, m2::MountOrientation::normal, kFrameWidth, kFrameHeight);
    CHECK(choice.mode == PreviewCMode::fixed_composite);
    runtime->PublishBase(choice.plan);
    LiveHandHost host;
    host.runtime = [runtime] { return runtime; };
    host.drawn_plan = [runtime] { return runtime->BasePlan(); };
    host.stopping = [] { return false; };
    host.closing = [] { return false; };
    host.log = [outside, outside_mutex](const std::string& line) {
        std::lock_guard lock(*outside_mutex);
        outside->push_back(line);
    };
    host.redact = [](std::string_view) { return std::string("redacted"); };
    auto lane = std::make_unique<LiveHandLane>(std::move(host));
    CHECK(AgentHandPress(*lane, LiveHandButton::right, false, runtime->Status().placement.serial) == LiveHandPressResult::started);
    const auto limit = Clock::now() + std::chrono::seconds(10);
    while (entered == 0 && Clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(entered == 1);
    std::atomic<bool> gone{false};
    std::thread destroyer([&] {
        lane.reset();
        gone = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(!gone);   // the lane waits for the check that runs
    hold = false;
    destroyer.join();
    CHECK(gone);
    std::lock_guard lock(*outside_mutex);
    bool line = false;
    for (const auto& text : *outside) line = line || text == "C live_hand_step result=error detail=redacted quality_accepted=0";
    CHECK(line);
}


// ---- The level rows ----
// The spelling of a mark is the pipe agreement's: the three marks of the part are written as the three of the pipe, one to one.
void LevelMarks() {
    const std::array<std::pair<LevelTextMark, std::string>, 3> marks{{{LevelTextMark::none, "none"}, {LevelTextMark::collecting, "collecting"},
        {LevelTextMark::body_unverified, "bodyUnverified"}}};
    for (const auto& [mark, spelling] : marks) {
        Expect(std::string(WpdAgentV2LevelMarkName(WpdAgentV2LevelMarkOf(mark))) == spelling, "the spelling of " + spelling);
        Expect(WpdAgentV2LevelMarkFromName(spelling) == WpdAgentV2LevelMarkOf(mark), "back from " + spelling);
    }
    CHECK(WpdAgentV2LevelMarkOf(LevelTextMark::none) != WpdAgentV2LevelMarkOf(LevelTextMark::collecting) &&
        WpdAgentV2LevelMarkOf(LevelTextMark::collecting) != WpdAgentV2LevelMarkOf(LevelTextMark::body_unverified) &&
        WpdAgentV2LevelMarkOf(LevelTextMark::none) != WpdAgentV2LevelMarkOf(LevelTextMark::body_unverified));
}

// Camera A near horizontal (roll 1.0, pitch -2.0), camera B with the lens down (no pitch): A's row gives the one-second mean in the part's words,
// B's row the one fixed sentence; with Live stopped both say the fixed sentence.
void LevelRows(const fs::path& folder) {
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
        world.level_b = D810LevelSample{D810LevelAngleOf(5U * 65536U), D810LevelAngleOf(0xffffffffU), D810LevelAngleOf(0xffffffffU)};
    }
    Agent agent(Boundaries(folder));
    auto state = State(agent);
    CHECK(state.level.size() == 2 && state.level[0].mark == WpdAgentV2LevelMark::None && state.level[1].text == kLevelNoneText);
    CHECK(StartAndDraw(agent).has_value());
    bool collecting_seen = false;
    const bool shown = PumpUntil(agent, [&] {
        state = State(agent);
        if (state.level[0].mark == WpdAgentV2LevelMark::Collecting) {
            collecting_seen = true;
            Expect(state.level[0].text == kLevelCollectingText, "the collecting sentence");
        }
        return state.level[0].mark == WpdAgentV2LevelMark::BodyUnverified;
    }, 10000);
    CHECK(shown);
    CHECK(state.level[0].text == std::string("水準器: 左右 1.0° / 前後 -2.0°") + kLevelTextSeparator + kLevelAverageNoteText);
    CHECK(state.level[0].position == "左側のカメラ" && state.level[1].position == "右側のカメラ");
    CHECK(state.level[1].mark == WpdAgentV2LevelMark::None && state.level[1].text == kLevelNoneText);
    std::cerr << "  collecting seen before the mean: " << (collecting_seen ? 1 : 0) << std::endl;
    // The words are renewed at most once a second while the kind of value stays: a new mean within the second does not change them.
    {
        std::lock_guard lock(world.mutex);
        world.level_a = D810LevelSample{D810LevelAngleOf(3U * 65536U), D810LevelAngleOf(358U * 65536U), D810LevelAngleOf(0xffffffffU)};
    }
    const auto held = State(agent).level[0].text;
    CHECK(held == state.level[0].text);
    CHECK(PumpUntil(agent, [&] { return State(agent).level[0].text.find("左右 3.0°") != std::string::npos; }, 10000));
    StopAndWait(agent);
    state = State(agent);
    CHECK(state.level[0].mark == WpdAgentV2LevelMark::None && state.level[0].text == kLevelNoneText && state.level[1].mark == WpdAgentV2LevelMark::None);
    std::lock_guard lock(world.mutex);
    world.level_a.reset();
    world.level_b.reset();
}


// The frame of one camera in stage 2 (the screen's per-camera display): the stage 1 session's answer, byte for byte, through the v2 codec;
// refused while Live does not run; and asked for in turn with compositeFrame it changes no serial and sends nothing to a camera (no body is
// looked for and no camera is made: the frame is read from memory).
std::optional<WpdAgentFramePayload> FrameOf(Agent& agent, const std::string& alias, std::string* code = nullptr, std::string* raw_out = nullptr) {
    WpdAgentV2Request request;
    request.request_id = NextId();
    request.operation = WpdAgentV2Operation::Frame;
    request.camera_alias = alias;
    const auto raw = agent.dispatcher.Handle(BuildWpdAgentV2Request(request));
    if (raw_out) *raw_out = raw;
    auto parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForFrame(request.request_id, alias, kAliases));
    if (!parse.ok) parse = ParseWpdAgentV2Response(raw, WpdAgentV2ResponseExpectation::ForRefusal(request.request_id));
    Expect(parse.ok, "a frame answer is read by the client's reader");
    if (code) *code = parse.response.result_code;
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&parse.response.payload)) return *frame;
    return std::nullopt;
}
void FramesInStageTwo(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    std::string code;
    for (const auto& alias : kAliases) {
        Expect(!FrameOf(agent, alias, &code) && code == "LiveViewFrameUnavailable", "no frame before Live: " + alias);
    }
    CHECK(StartAndDraw(agent).has_value());
    world.frames_held = true;
    // The frames are held once both cameras' numbers stay the same over six reads in a row (each read is a tick and 20 ms apart: longer than
    // one period of the loop of C, which has drawn the last pair by then).
    {
        std::array<std::uint32_t, 2> before{}, now{};
        int same = 0;
        CHECK(PumpUntil(agent, [&] {
            for (std::size_t index = 0; index < kAliases.size(); ++index) {
                const auto frame = agent.session.StageOneFrame(kAliases[index]);
                const auto* payload = std::get_if<WpdAgentFramePayload>(&frame);
                now[index] = payload ? payload->frame_number : 0;
            }
            same = (now == before && now[0] != 0 && now[1] != 0) ? same + 1 : 0;
            before = now;
            return same >= 6;
        }, 5000));
    }
    // The pair does not change: C is not drawn again (its number stays) while it is still shown.
    const auto held_picture = CompositeFrame(agent);
    CHECK(held_picture.has_value());
    for (const auto& alias : kAliases) {
        std::string raw;
        const auto v2 = FrameOf(agent, alias, &code, &raw);
        const auto v1 = agent.session.StageOneFrame(alias);
        const auto* first = std::get_if<WpdAgentFramePayload>(&v1);
        Expect(v2.has_value() && first != nullptr, "a frame from both stages: " + alias);
        if (!v2 || !first) continue;
        Expect(v2->camera_alias == first->camera_alias && v2->frame_number == first->frame_number && v2->width == first->width &&
            v2->height == first->height && v2->jpeg == first->jpeg, "the stage 1 session's frame, unchanged: " + alias);
        Expect(raw.find("\"frameBase64\":\"" + EncodeWpdAgentBase64(first->jpeg) + "\"") != std::string::npos, "the same bytes on the pipe: " + alias);
        Expect(first->jpeg.size() == 6 && first->jpeg[2] == (alias == "CAM-A" ? 0xA1 : 0xB2), "the camera's own frame: " + alias);
    }
    // In turn with compositeFrame: nothing moves P, nothing is looked for, no camera is made; every frame is one read from memory.
    const auto serial = State(agent).placement.serial;
    const int discovered = world.discover_calls, made = world.cameras_made, reads = world.jpeg_reads;
    int frames = 0;
    for (int round = 0; round < 10; ++round) {
        for (const auto& alias : kAliases) {
            if (FrameOf(agent, alias)) ++frames;
            const auto picture = CompositeFrame(agent);
            CHECK(picture.has_value() && held_picture && picture->frame_number == held_picture->frame_number);
        }
    }
    CHECK(frames == 20);
    CHECK(State(agent).placement.serial == serial);
    CHECK(world.discover_calls == discovered && world.cameras_made == made);
    CHECK(world.jpeg_reads - reads == 20);
    world.frames_held = false;
    StopAndWait(agent);
    for (const auto& alias : kAliases) {
        Expect(!FrameOf(agent, alias, &code) && code == "LiveViewFrameUnavailable", "no frame after Live: " + alias);
    }
}

// The words of where a camera is come from the profile's camera order: A on the left for a profile that puts A on the left; for a profile
// that puts the cameras one above the other, no sides (the place in the registered order). Every condition v3 that the tool makes has the
// left/right order (the fixed composite needs it), so the other order is checked on the function that reads it.
void PositionWordsFromTheProfile(const fs::path& folder) {
    const auto read = ReadAgentCondition(folder, kHash);
    CHECK(read.Read() && read.source.loaded_v3->profile.parameters.layout == a0::m2::StitchLayout::camera_a_left_camera_b_right);
    CHECK(read.camera_order && *read.camera_order == kAliases);
    CHECK(AgentCameraOrderOf(a0::m2::StitchLayout::camera_a_left_camera_b_right) == std::optional<std::vector<std::string>>(kAliases));
    const auto top_bottom = AgentCameraOrderOf(a0::m2::StitchLayout::camera_a_top_camera_b_bottom);
    CHECK(!top_bottom.has_value());
    CHECK(WpdAgentV2PositionWord("CAM-A", kAliases, top_bottom ? &*top_bottom : nullptr, WpdAgentV2PositionWordKind::Camera) == "1 台目のカメラ");
    CHECK(WpdAgentV2PositionWord("CAM-B", kAliases, top_bottom ? &*top_bottom : nullptr, WpdAgentV2PositionWordKind::Video) == "2 台目の映像");
    // A condition that is not read has no order.
    const auto empty = NewFolder("no-order");
    CHECK(!ReadAgentCondition(empty, kHash).camera_order.has_value());
    std::error_code ignored;
    fs::remove_all(empty, ignored);
}

// The settings folder must be given and absolute: an empty or relative one is not read (it would be read from the current folder), even when
// the current folder holds a condition that could be read.
void FolderMustBeAbsolute(const fs::path& folder) {
    CHECK(ReadAgentCondition(fs::path{}, kHash).code == AgentConditionCode::unreadable);
    CHECK(ReadAgentCondition(fs::path("relative"), kHash).code == AgentConditionCode::unreadable);
    const auto before = fs::current_path();
    fs::current_path(folder);
    CHECK(ReadAgentCondition(folder, kHash).Read());   // the folder itself is read
    CHECK(ReadAgentCondition(fs::path{}, kHash).code == AgentConditionCode::unreadable);
    CHECK(ReadAgentCondition(fs::path("."), kHash).code == AgentConditionCode::unreadable);
    {
        Agent agent(Boundaries(fs::path{}));
        CHECK(Press(agent, WpdAgentV2Press::StartLive) == "PressAccepted");
        CHECK(PumpUntil(agent, [&] { const auto s = State(agent); return s.cameras.size() == 2 && s.cameras[0].state == WpdAgentCameraState::Live; }, 5000));
        const auto state = State(agent);
        CHECK(RowText(state, "status") == AgentConditionText(AgentConditionCode::unreadable));
        CHECK(state.placement.source == WpdAgentV2PlacementSource::None && !CompositeFrame(agent).has_value());
        StopAndWait(agent);
    }
    fs::current_path(before);
}

// The loop of C never takes a period below its floor (a host that gives 0 would make it spin).
void CompositePeriodFloor(const fs::path& folder) {
    const auto read = ReadAgentCondition(folder, kHash);
    CHECK(read.Read());
    if (!read.Read()) return;
    const auto& loaded = *read.source.loaded_v3;
    LiveRegistrationRuntime::Config config;
    config.base_pose = loaded.condition.base_pose;
    config.condition_sha256 = loaded.file_sha256;
    AgentCompositeLane::Config lane;
    lane.source = read.source;
    lane.runtime = std::make_shared<LiveRegistrationRuntime>(std::move(config), loaded.profile.parameters);
    for (const auto period : {std::chrono::milliseconds(0), std::chrono::milliseconds(-5), std::chrono::milliseconds(19)}) {
        lane.period = period;
        const AgentCompositeLane made(lane);
        CHECK(made.Period() == kAgentCompositeMinimumPeriod);
    }
    lane.period = std::chrono::milliseconds(20);
    CHECK(AgentCompositeLane(lane).Period() == std::chrono::milliseconds(20));
    lane.period = kAgentCompositePeriod;
    CHECK(AgentCompositeLane(lane).Period() == kAgentCompositePeriod);
}

// The v2 dispatcher talks with its parent only: the parent's process id is allowed, another is not, and a dispatcher with no parent id allows
// none.
void PeerOfTheDispatcher(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    CHECK(agent.dispatcher.PeerAllowed(4242));
    CHECK(!agent.dispatcher.PeerAllowed(4243));
    const Dispatcher orphan(agent.session, 0, [] { return true; }, [](std::string_view) {});
    CHECK(!orphan.PeerAllowed(0) && !orphan.PeerAllowed(4242));
}

// One camera stops sending (B holds its frame, A goes on): as in the development preview, C is drawn only while both frames are new
// (PreviewPairFresh, two seconds), so C stops, compositeFrame is refused and the band says that C waits; it comes back when B sends again.
void OneCameraStops(const fs::path& folder) {
    Agent agent(Boundaries(folder));
    CHECK(StartAndDraw(agent).has_value());
    world.frames_held_b = true;
    CHECK(PumpUntil(agent, [&] { return !CompositeFrame(agent).has_value(); }, 10000));
    auto state = State(agent);
    CHECK(state.composite.status != WpdAgentV2CompositeStatus::Drawn);
    CHECK(RowText(state, "status") == AgentCompositeWaitingText());
    const auto encoded = encoder_calls.load();
    PumpUntil(agent, [] { return false; }, 300);
    CHECK(encoder_calls == encoded);   // nothing is drawn from the old frame of B
    CHECK(!CompositeFrame(agent).has_value());
    world.frames_held_b = false;
    CHECK(PumpUntil(agent, [&] { return CompositeFrame(agent).has_value(); }, 10000));
    state = State(agent);
    CHECK(state.composite.status == WpdAgentV2CompositeStatus::Drawn && Row(state, "status") == nullptr);
    StopAndWait(agent);
}

// ---------------------------------------------------------------------------------------------------------------------
// The sources.
// ---------------------------------------------------------------------------------------------------------------------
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

void Sources(const fs::path& root) {
    const std::string inc = "src/phase0/include/a0/phase0/experimental/";
    const std::vector<std::string> lanes{inc + "agent_stage2_condition.hpp", inc + "agent_stage2_composite.hpp",
        inc + "wpd_camera_agent_v2_dispatcher.hpp", inc + "wpd_camera_agent_v2_session.hpp", inc + "agent_stage2_hand.hpp",
        inc + "agent_stage2_level.hpp"};
    // The settings folder and the condition file are named once each, in the condition header, by the same expressions as the window's.
    const auto condition = Source(root, lanes[0]);
    CHECK(Count(condition, "return WpdPhase0Folder();") == 1 && Count(condition, "WpdPhase0Folder()") == 1);
    CHECK(Count(condition, "return folder / a0::m2::experimental::kFixedCompositeConditionName;") == 1 &&
        Count(condition, "kFixedCompositeConditionName") == 1);
    CHECK(Count(condition, "WpdAppDataFolder") == 0 && Count(condition, "AgentIdentityMapPath") == 0);
    for (std::size_t index = 1; index < lanes.size(); ++index) {
        const auto text = Source(root, lanes[index]);
        Expect(Count(text, "WpdPhase0Folder") == 0 && Count(text, "WpdAppDataFolder") == 0 && Count(text, "kFixedCompositeConditionName") == 0,
            "no other place names a folder: " + lanes[index]);
    }
    // The places of the window, by their own expressions, counted per file (a change to one of them changes a count).
    const auto window_ui = Source(root, "src/phase0/experimental/wpd_dual_preview_ui.hpp");
    CHECK(Count(window_ui, "WpdPhase0Folder()/a0::m2::experimental::kFixedCompositeConditionName") == 2);
    CHECK(Count(window_ui, "WpdPhase0Folder()") == 2);
    CHECK(Count(window_ui, "WpdAppDataFolder()/\"wpd-pair-reviews\"") == 1 && Count(window_ui, "WpdAppDataFolder()") == 1);
    const auto recalibration = Source(root, "src/phase0/experimental/wpd_recalibration_ui.hpp");
    CHECK(Count(recalibration, ":WpdPhase0Folder();") == 1 && Count(recalibration, "WpdPhase0Folder()") == 1);
    CHECK(Count(recalibration, "WpdAppDataFolder()/\"wpd-pair-reviews\"") == 1 && Count(recalibration, "WpdAppDataFolder()") == 1);
    const auto window_main = Source(root, "src/phase0/experimental/wpd_dual_preview_main.cpp");
    CHECK(Count(window_main, "WpdPhase0Folder()/kMountOrientationSettingsName") == 1);
    // The same folders as paths (nothing is opened).
    CHECK(AgentSettingsFolder() == WpdPhase0Folder());
    CHECK(AgentConditionFile(AgentSettingsFolder()) == WpdPhase0Folder() / m2::kFixedCompositeConditionName);
    // The dispatcher judges a press by WpdAgentV2JudgePress only, and the session's rule is asked from inside it.
    const auto dispatcher = Source(root, lanes[2]);
    CHECK(Count(dispatcher, "WpdAgentV2JudgePress(") == 1);
    CHECK(Count(dispatcher, ".Remember(") == 0 && Count(dispatcher, "WpdAgentV2StepTargetRejection") == 0);
    CHECK(Count(dispatcher, "session_.Press(") == 1);
    const auto judge_at = dispatcher.find("WpdAgentV2JudgePress(");
    const auto press_at = dispatcher.find("session_.Press(");
    CHECK(judge_at != std::string::npos && press_at != std::string::npos && press_at > judge_at && press_at - judge_at < 200);
    // The Agent's one entrance into the hand lane carries the serial of the picture, always.
    const auto hand = Source(root, inc + "agent_stage2_hand.hpp");
    CHECK(Count(hand, "lane.Press(") == 1 && Count(hand, "std::uint64_t seen_serial)") == 1 && Count(hand, "std::optional<std::uint64_t> seen_serial") == 0);
    const auto session_source = Source(root, inc + "wpd_camera_agent_v2_session.hpp");
    CHECK(Count(session_source, "AgentHandPress(") == 1 && Count(session_source, "->Press(") == 0 && Count(session_source, ".Press(") == 2);
    CHECK(Count(session_source, "AgentHandSessionBegins(") == 1 && Count(session_source, "NoteNonHandPlacementChange") == 0);
    CHECK(Count(session_source, "AgentHandSessionEnds(") == 1 && Count(session_source, ".Drain(") == 0 && Count(session_source, "SetNotice(") == 0);
    // The order of the development preview's session start: the hand lane ends the session before (the check that runs is waited for, what
    // waited is dropped and the sentence is said again) before the machine is copied, and both before the condition is read; the new
    // session is noted after its runtime is made. The machine is kept apart from the runtime.
    CHECK(Count(session_source, "placement_carry_=runtime_->PlacementMachine();") == 2 && Count(session_source, "config.placement=placement_carry_;") == 1);
    {
        const auto ends = session_source.find("AgentHandSessionEnds(");
        const auto copy = session_source.find("placement_carry_=runtime_->PlacementMachine();");
        const auto read = session_source.find("ReadAgentCondition(");
        const auto made = session_source.find("std::make_shared<LiveRegistrationRuntime>(");
        const auto begins = session_source.find("AgentHandSessionBegins(");
        CHECK(ends != std::string::npos && ends < copy && copy < read && read < made && made < begins && begins != std::string::npos);
    }
    // An allowed StartLive is answered as taken whatever the lanes do: the beginning of the lanes is called inside one try, once.
    CHECK(Count(session_source, "BeginLanesOrThrow();") == 1 && Count(session_source, "BeginLanes();") == 1);
    {
        const auto call = session_source.find("BeginLanesOrThrow();");
        const auto opened = session_source.rfind("try{", call);
        CHECK(call != std::string::npos && opened != std::string::npos && call - opened < 40);
    }
    // The test boundary that holds a check reaches the gate in one place, from the boundaries only.
    CHECK(Count(session_source, ".hold") == 1 && Count(session_source, "gate_.hold=boundaries_.check_hold;") == 1);
    CHECK(Count(hand, "lane.Drain()") == 1 && Count(hand, "lane.SetNotice(dropped ? LiveHandQueueLostText(dropped) : std::string());") == 1);
    // The spelling of a level mark is written in the pipe agreement only, not in the part.
    CHECK(Count(Source(root, inc + "d810_level_text.hpp"), "\"bodyUnverified\"") == 0);
    CHECK(Count(Source(root, inc + "agent_stage2_level.hpp"), "\"bodyUnverified\"") == 0);
    // The words the Agent must not carry, and no #if, in the lanes.
    for (const auto& lane : lanes) {
        const auto text = Source(root, lane);
        for (const char* word : {"#if", "GetEnvironmentVariable", "getenv", "dupenv", "LoadLibrary", "GetProcAddress", "WpdSettings",
                 "DefaultIdentityMapPath", "wpd_dual_preview_", "live_placement_controls_ui", "live_registration_estimate", "EstimateLiveRegistration",
                 "ConnectedLiveEstimatorEntrance", "RegOpenKey", "SendCommand", "ProductLiveCamera", "WpdProductLiveGate", "IPortableDevice",
                 "CoInitialize"}) {
            Expect(text.find(word) == std::string::npos, lane + " does not hold " + word);
        }
    }
    // The Agent's filter of a log line is defined once under src/ (the stage 2 lanes shorten their hashes with a function of another name),
    // and a line of the lanes is shortened first and then given to the host's Log.
    {
        std::size_t filters = 0, shorteners = 0;
        for (const auto& entry : fs::recursive_directory_iterator(root / "src")) {
            if (!entry.is_regular_file()) continue;
            const auto extension = entry.path().extension().string();
            if (extension != ".hpp" && extension != ".h" && extension != ".cpp") continue;
            const auto text = ReadAll(entry.path());
            filters += Count(text, "inline std::string AgentLogLine(");
            shorteners += Count(text, "inline std::string AgentShortHashes(");
        }
        CHECK(filters == 1 && shorteners == 1);
        CHECK(Count(session_source, "Log(AgentShortHashes(line));") == 1 && Count(session_source, "AgentLogLine(") == 0);
    }
    // Not on yet: the Agent's main reads none of the stage 2 headers and no word of v2.
    const auto agent_main = Source(root, "src/phase0/wpd_camera_agent_main.cpp");
    for (const char* word : {"agent_stage2_", "wpd_camera_agent_v2", "WpdAgentV2", "WpdCameraAgentV2", "wpd-dual.v2", "live_hand_lane", "d810_level_text", "check_hold"}) {
        Expect(agent_main.find(word) == std::string::npos, std::string("the Agent's main does not read ") + word);
    }
}


// The map of this executable (the lanes, the dispatcher and the session as the Agent will hold them): the entrance of the live estimate is not
// linked. Until the registration components are split out of the content registration library, the library's object is linked whole for the
// orientation of the cameras; whether its estimate is kept is written out for the report, not checked here.
void MapOfThisExecutable(const char* argv0) {
    fs::path map = fs::path(argv0);
    map.replace_extension(".map");
    const auto text = ReadAll(map);
    Expect(!text.empty(), "the map of the test executable is read");
    if (text.empty()) return;
    // The control: the same search finds a function that the lanes do link (the check of a hand step, which the Agent always needs), so that
    // an absent name below is absent from the map and not missed by the search.
    Expect(text.find("?CheckHandStep@") != std::string::npos, "the search finds a function that is linked: CheckHandStep");
    for (const char* name : {"EstimateLiveRegistration", "ConnectedLiveEstimatorEntrance", "LiveEstimateDetail"}) {
        // A function's decorated name begins "?<name>@"; a string literal that holds the name (the word lists of this test) does not.
        Expect(text.find(std::string("?") + name + "@") == std::string::npos, std::string("the map has no ") + name);
    }
    std::cerr << "  map: EstimateRegistrationOnGrid " << (text.find("EstimateRegistrationOnGrid") == std::string::npos ? "absent" : "present")
              << std::endl;
}
}  // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc != 3) throw std::invalid_argument("expected the repository root and the shared rig profile v2 fixture folder");
        const fs::path root = argv[1], fixtures = argv[2];
        profile_path = fixtures / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        const auto step = [](const char* name) { std::cerr << "[" << name << "]" << std::endl; };
        step("sources");
        Sources(root);
        MapOfThisExecutable(argv[0]);
        const auto normal = MakeSettings("normal", false, kRegion);
        const auto rotated = MakeSettings("rotated", true, kRegion);
        step("before live");
        BeforeLive(normal);
        step("start while the bodies are looked for");
        StartWhileTheBodiesAreLookedFor(normal);
        step("lanes stop when the start ends");
        LanesStopWhenTheStartEnds(normal);
        step("draws with P");
        DrawsWithP(normal, rotated);
        step("freezes the drawn pair before still");
        FreezesTheDrawnPairBeforeStill(normal);
        step("log lines");
        LogLines();
        step("placement goes on");
        PlacementGoesOn(normal);
        step("condition refused");
        ConditionRefused();
        step("control ledger");
        ControlLedger(normal);
        step("hand steps");
        HandSteps(normal);
        step("unreadable after read");
        UnreadableAfterRead(normal);
        step("presses dropped by the stop");
        PressesDroppedByTheStop(normal);
        step("presses dropped when a session begins");
        PressesDroppedWhenASessionBegins(normal);
        step("the ending waits for the lanes");
        EndingWaitsForTheLanes(normal);
        step("step ledger");
        StepLedger(normal);
        step("lane waits for its check");
        LaneWaitsForItsCheck(normal);
        step("frames in stage 2");
        FramesInStageTwo(normal);
        step("one camera stops");
        OneCameraStops(normal);
        step("position words from the profile");
        PositionWordsFromTheProfile(normal);
        step("the folder must be absolute");
        FolderMustBeAbsolute(normal);
        step("the period of C has a floor");
        CompositePeriodFloor(normal);
        step("the peer of the dispatcher");
        PeerOfTheDispatcher(normal);
        step("level");
        LevelMarks();
        LevelRows(normal);
        LogLines();
        std::error_code ignored;
        for (const auto& folder : {normal, rotated}) fs::remove_all(folder, ignored);
    } catch (const std::exception& e) {
        ++failures;
        std::cerr << "unexpected exception: " << e.what() << '\n';
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
