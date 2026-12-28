// The tilt against the mat that the camera agent keeps and says (#440). Camera free, file free, window free, clock free: the measuring is
// a made-up function, and every moment is a made-up point of a steady clock.
//
// Part 1, the board (mat_tilt_board.hpp, the part the development preview uses as well): a pair capture is queued once; the measurement
// of a pair runs once, on a thread of its own, and only when the host says it may start; a pair queued meanwhile is not settled by the
// measurement before it; a measuring that fails leaves nothing "measuring"; a body that says near horizontal marks the value old; the
// words say how long ago, never the time of day; the log lines hold no path.
//
// Part 2, the session (wpd_camera_agent_v3_session.hpp): what a capture hands the session, what the level row of each camera says, and that
// nothing that decides reads it.
//
// The repository root is given as the first argument, for the checks of the source text.

#include "a0/phase0/experimental/wpd_camera_agent_v3_dispatcher.hpp"
#include "a0/phase0/experimental/mat_tilt_board.hpp"
#include "record_root_test_seam.hpp"

#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
namespace mtd = a0::m2::experimental::grid_sheet_tilt_display;
namespace gst = a0::m2::experimental::grid_sheet_tilt;
namespace mr = a0::m2::render;
using namespace a0::phase0::experimental;
using Clock = mtd::MatTiltClock;

unsigned checks = 0;

void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

const Clock::time_point kTaken{std::chrono::hours{10}};
const Clock::time_point kNow = kTaken + std::chrono::minutes{12};

gst::GridSheetProfile Profile() {
    return gst::GridSheetProfile{mr::CameraProjection(mr::CameraIntrinsics(10000, 10000, 3680, 2456), mr::LensDistortion(0, 0, 0, 0, 0),
        mr::Matrix3{1, 0, 0, 0, 1, 0, 0, 0, 1}), 7360, 4912};
}

mtd::MatTiltMeasurement Value(double tilt, double x, double y) {
    gst::GridSheetTiltOutcome outcome;
    outcome.refusal = gst::GridSheetRefusal::none;
    gst::GridSheetTilt value;
    value.tilt_deg = tilt;
    value.lean_screen_deg = {x, y};
    outcome.tilt = value;
    mtd::MatTiltMeasurement measurement;
    measurement.outcome = outcome;
    measurement.refusal_code = "none";
    measurement.result = mtd::MatTiltResultOf(outcome);
    return measurement;
}

std::vector<MatTiltSource> TwoSources(Clock::time_point taken, bool with_profile = true) {
    std::vector<MatTiltSource> sources;
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        MatTiltSource source;
        source.camera = alias;
        source.original = fs::path("original-") / alias;
        if (with_profile) source.profile = Profile();
        source.taken = taken;
        sources.push_back(std::move(source));
    }
    return sources;
}

struct Lines {
    std::mutex mutex;
    std::vector<std::string> lines;
    std::function<void(const std::string&)> Sink() {
        return [this](const std::string& line) {
            std::lock_guard lock(mutex);
            lines.push_back(line);
        };
    }
    std::vector<std::string> Taken() {
        std::lock_guard lock(mutex);
        return lines;
    }
};

// A measuring that counts its calls and gives the value it was told to give.
struct FakeMeasure {
    std::atomic<unsigned> calls{};
    std::vector<std::string> cameras;
    std::mutex mutex;
    double tilt{2.0};
    bool throws{false};
    MatTiltMeasureOne Function() {
        return [this](const MatTiltSource& source) {
            ++calls;
            {
                std::lock_guard lock(mutex);
                cameras.push_back(source.camera);
            }
            if (throws) throw std::runtime_error("measuring failed");
            return Value(tilt, 0.0, tilt);
        };
    }
};

void RunToTheEnd(MatTiltBoard& board, FakeMeasure& measure, const MatTiltLowPriority& low = {}) {
    board.Advance(true, measure.Function(), low);
    board.Wait();
    board.Advance(false, measure.Function(), low);
}

D810LevelSample Sample(bool roll_measured, bool pitch_measured) {
    const auto angle = [](bool measured) { return D810LevelAngleOf(measured ? static_cast<std::uint32_t>(3.0 * 65536.0) : 0xffffffffu); };
    return D810LevelSample{angle(roll_measured), angle(pitch_measured), angle(false)};
}

void TestQueueAndOnePairOneMeasurement() {
    Lines log;
    MatTiltBoard board(log.Sink());
    FakeMeasure measure;
    // Nothing is queued: nothing waits, nothing starts, even when the host says it may.
    board.Advance(true, measure.Function(), {});
    Check(!board.waiting && !board.future.valid() && measure.calls == 0, "nothing queued, nothing measured");
    board.Queue({});
    Check(!board.waiting && board.pairs == 0, "an empty queue is not a pair");

    board.Queue(TwoSources(kTaken));
    Check(board.waiting && board.waiting->sources.size() == 2 && board.waiting->tokens.size() == 2 && board.pairs == 1 && board.waiting->pair == 1,
        "a pair capture is queued as one job of two sources");
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        const auto record = board.Snapshot(alias);
        Check(record.measuring && !record.last && !record.refused && record.captures_since == 1, "each camera says measuring, and counts the capture");
    }
    // The host holds it back: it waits, and the cameras go on saying measuring.
    board.Advance(false, measure.Function(), {});
    Check(board.waiting && !board.future.valid() && measure.calls == 0 && board.Snapshot("CAM-A").measuring, "the host holds the measurement back");
    // The host lets it start: each source is measured once, A then B.
    RunToTheEnd(board, measure);
    Check(measure.calls == 2 && measure.cameras == std::vector<std::string>{"CAM-A", "CAM-B"}, "each original of the pair is measured once, A then B");
    Check(!board.waiting && !board.future.valid(), "the job is gone, and the thread is taken");
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        const auto record = board.Snapshot(alias);
        Check(!record.measuring && record.last && record.last->result.tilt_deg == 2.0 && record.last->taken == kTaken && record.captures_since == 0 && !record.stale,
            "the value is kept with the moment its picture was taken, and the count of captures since is 0");
    }
    // Never again for the same pair, never on a timer: any number of later steps measure nothing.
    for (int i = 0; i < 50; ++i) board.Advance(true, measure.Function(), {});
    board.Wait();
    Check(measure.calls == 2, "no further measurement without a new pair");
    // A new pair is measured once more, and only then.
    board.Queue(TwoSources(kTaken + std::chrono::minutes{3}));
    Check(board.pairs == 2 && board.Snapshot("CAM-A").captures_since == 1 && board.Snapshot("CAM-A").last->result.tilt_deg == 2.0, "the next pair keeps the value before it");
    RunToTheEnd(board, measure);
    Check(measure.calls == 4 && board.Snapshot("CAM-B").last->taken == kTaken + std::chrono::minutes{3}, "the next pair is measured once");
    Check(!log.Taken().empty(), "every measurement has its line in the log");
}

void TestOnlyTheNewestPairSettles() {
    Lines log;
    MatTiltBoard board(log.Sink());
    // A pair is queued; its measurement runs; meanwhile the next pair is queued. The measurement that ends neither settles the cameras
    // nor says their picture could not be read: they go on saying measuring for the later pair.
    board.Queue(TwoSources(kTaken));
    const auto first = std::move(*board.waiting);
    board.waiting.reset();
    board.RunJob(first, [&] {
        board.SettleSource(first.sources[0], Value(1.0, 1.0, 0.0), first.tokens[0], first.pair);
        board.Queue(TwoSources(kTaken + std::chrono::minutes{5}));
        throw std::runtime_error("measuring failed");
    }, {});
    const auto a = board.Snapshot("CAM-A");
    const auto b = board.Snapshot("CAM-B");
    Check(a.measuring && b.measuring && !a.refused && !b.refused && a.last && a.last->result.tilt_deg == 1.0 && !b.last,
        "the later pair keeps both cameras measuring when the pair before it ends; the value A got before stays");
    Check(board.waiting && board.waiting->pair == 2, "the later pair waits");
    // The later pair is measured and settles both.
    FakeMeasure measure;
    measure.tilt = 3.0;
    RunToTheEnd(board, measure);
    Check(board.Snapshot("CAM-A").last && board.Snapshot("CAM-A").last->result.tilt_deg == 3.0 && !board.Snapshot("CAM-B").measuring, "the later pair settles both");
    // A pair that waits and was not started is replaced by the next one, also by one with nothing to measure.
    board.Queue(TwoSources(kTaken));
    Check(board.waiting.has_value(), "a pair waits");
    board.Queue(TwoSources(kTaken, false));
    Check(!board.waiting && !board.Snapshot("CAM-A").measuring && board.Snapshot("CAM-A").refused == mtd::MatTiltReason::no_settings &&
        board.Snapshot("CAM-A").last && board.Snapshot("CAM-A").last->result.tilt_deg == 3.0,
        "a pair without settings replaces the pair that waits: it says why at once, and the value before it stays");
    Check(board.Snapshot("CAM-A").captures_since == 2, "the capture without settings is counted too");
}

void TestFailureLeavesNothingMeasuring() {
    Lines log;
    MatTiltBoard board(log.Sink());
    FakeMeasure measure;
    measure.throws = true;
    board.Queue(TwoSources(kTaken));
    RunToTheEnd(board, measure);
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        const auto record = board.Snapshot(alias);
        Check(!record.measuring && record.refused == mtd::MatTiltReason::picture_unreadable && !record.last,
            "a measuring that throws says the picture could not be read, per source");
    }
    // The job's own failure (the thread's priority step throws): no camera is left measuring either.
    board.Queue(TwoSources(kTaken));
    const auto job = std::move(*board.waiting);
    board.waiting.reset();
    unsigned measured = 0;
    board.RunJob(job, [&] { ++measured; }, [](const std::function<void()>&) { throw std::runtime_error("com start failed"); });
    Check(measured == 0 && !board.Snapshot("CAM-A").measuring && board.Snapshot("CAM-A").refused == mtd::MatTiltReason::picture_unreadable,
        "a thread step that fails leaves nothing measuring");
    bool failure_logged = false;
    for (const auto& line : log.Taken()) failure_logged = failure_logged || line == "mat_tilt_thread_failed=1";
    Check(failure_logged, "the failure of the thread is logged");
    // A source without a profile is not measured: the board says why, without calling the measuring.
    MatTiltBoard other(log.Sink());
    FakeMeasure none;
    MatTiltJob job_without;
    job_without.sources = TwoSources(kTaken, false);
    job_without.tokens = {0, 0};
    job_without.pair = 1;
    {
        std::lock_guard lock(other.mutex);
        other.pairs = 1;
        other.CameraLocked("CAM-A").pair = 1;
        other.CameraLocked("CAM-B").pair = 1;
    }
    other.MeasureSources(job_without, none.Function());
    Check(none.calls == 0 && other.Snapshot("CAM-A").refused == mtd::MatTiltReason::no_settings, "a source without a profile is refused as that, and nothing is measured");
}

void TestLowPriorityStep() {
    Lines log;
    MatTiltBoard board(log.Sink());
    FakeMeasure measure;
    unsigned steps = 0;
    const MatTiltLowPriority low = [&](const std::function<void()>& run) {
        ++steps;
        run();
    };
    board.Queue(TwoSources(kTaken));
    RunToTheEnd(board, measure, low);
    Check(steps == 1 && measure.calls == 2, "the measuring of a pair runs through the host's step once");
    // The thread of the measuring is not the thread of the host.
    std::thread::id measuring_thread;
    MatTiltBoard second(log.Sink());
    second.Queue(TwoSources(kTaken));
    second.Advance(true, [&](const MatTiltSource&) {
        measuring_thread = std::this_thread::get_id();
        return Value(1.0, 0.0, 1.0);
    }, {});
    second.Wait();
    Check(measuring_thread != std::thread::id{} && measuring_thread != std::this_thread::get_id(), "the measuring runs on a thread of its own");
}

void TestWaitAndEnd() {
    Lines log;
    std::atomic<bool> release{false};
    std::atomic<bool> started{false};
    std::atomic<bool> finished{false};
    {
        MatTiltBoard board(log.Sink());
        board.Queue(TwoSources(kTaken));
        board.Advance(true, [&](const MatTiltSource&) {
            started = true;
            while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            finished = true;
            return Value(1.0, 0.0, 1.0);
        }, {});
        while (!started) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        Check(board.Busy(), "a measurement that runs is busy");
        // A step while it runs starts nothing and takes nothing.
        board.Advance(true, [](const MatTiltSource&) { return Value(9.0, 0.0, 9.0); }, {});
        Check(board.Busy() && !board.waiting, "no second measurement while one runs");
        std::thread releaser([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            release = true;
        });
        board.Wait();
        releaser.join();
        Check(finished && !board.Busy(), "the host that ends waits for the measurement that runs");
    }
    // The destructor waits too: a measurement still running when the board goes is waited for.
    release = false;
    started = false;
    finished = false;
    std::thread releaser;
    {
        MatTiltBoard board(log.Sink());
        board.Queue(TwoSources(kTaken));
        board.Advance(true, [&](const MatTiltSource&) {
            started = true;
            while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            finished = true;
            return Value(1.0, 0.0, 1.0);
        }, {});
        while (!started) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        releaser = std::thread([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            release = true;
        });
    }
    releaser.join();
    Check(finished, "the board's end waits for the measurement that runs");
}

void TestBodyLevelMarksOld() {
    Lines log;
    MatTiltBoard board(log.Sink());
    FakeMeasure measure;
    board.Queue(TwoSources(kTaken));
    RunToTheEnd(board, measure);
    // Only a body that says near horizontal (a measured pitch) marks a value old; the other poses and no data do not.
    board.NoteBodyLevel("CAM-A", std::nullopt);
    board.NoteBodyLevel("CAM-A", Sample(true, false));
    board.NoteBodyLevel("CAM-A", Sample(false, false));
    Check(!board.Snapshot("CAM-A").stale && board.Snapshot("CAM-A").moves == 0, "a body not near horizontal does not mark old");
    board.NoteBodyLevel("CAM-A", Sample(true, true));
    Check(board.Snapshot("CAM-A").stale && board.Snapshot("CAM-A").moves == 1 && !board.Snapshot("CAM-B").stale, "a body near horizontal marks its own camera's value old");
    // The words of an old value say it, and say how long ago.
    const auto words = mtd::MatTiltTextOf(board.Snapshot("CAM-A"), kNow);
    Check(words.first.rfind("傾き（古い）: ", 0) == 0 && words.second.rfind("12 分前の写真", 0) == 0 && words.first_grey && words.second_grey,
        "an old value is said old, with its age");
    // A body that moves while the next pair is measured: the new value is old at once.
    board.Queue(TwoSources(kTaken + std::chrono::minutes{1}));
    board.BodyMoved("CAM-B");
    RunToTheEnd(board, measure);
    Check(board.Snapshot("CAM-B").stale && board.Snapshot("CAM-B").last->taken == kTaken + std::chrono::minutes{1},
        "a body that moved while its pair waited marks the new value old");
    Check(!board.Snapshot("CAM-A").stale && board.Snapshot("CAM-A").last->taken == kTaken + std::chrono::minutes{1},
        "a new value with no move since its pair was queued is not old");
}

void TestWordsSayHowLongAgoNeverTheTime() {
    Lines log;
    MatTiltBoard board(log.Sink());
    FakeMeasure measure;
    board.Queue(TwoSources(kTaken));
    RunToTheEnd(board, measure);
    const auto record = board.Snapshot("CAM-A");
    const auto has_time_of_day = [](const std::string& text) {
        for (std::size_t i = 1; i + 2 < text.size(); ++i)
            if (text[i] == ':' && text[i - 1] >= '0' && text[i - 1] <= '9' && text[i + 1] >= '0' && text[i + 1] <= '9' && text[i + 2] >= '0' && text[i + 2] <= '9') return true;
        return false;
    };
    for (int minutes = 0; minutes <= 180; minutes += 5) {
        const auto words = mtd::MatTiltTextOf(record, kTaken + std::chrono::minutes{minutes});
        Check(!has_time_of_day(words.first) && !has_time_of_day(words.second), "no time of day at " + std::to_string(minutes) + " minutes");
        Check(words.second.find("の写真で測りました") != std::string::npos, "the age is said at " + std::to_string(minutes) + " minutes");
    }
    Check(mtd::MatTiltTextOf(record, kNow).second == "補正できる範囲（3.5°）の内です。12 分前の写真で測りました", "the second line of a tilted value");
    // The captures after a value are said after the age.
    board.Queue(TwoSources(kTaken + std::chrono::minutes{20}, false));
    const auto after = board.Snapshot("CAM-A");
    Check(after.captures_since == 1 && mtd::MatTiltTextOf(after, kNow).second.find("（その後 1 回撮影しました）") != std::string::npos,
        "a capture after the value is counted and said");
}

void TestSourcesOfAPairAndTheLog() {
    // A selection with no condition: two sources, A then B, no profile (nothing is measured), the moment is carried.
    a0::m2::experimental::FixedCompositeSelection none;
    const auto sources = MatTiltSourcesOf(none, {fs::path("a.jpg"), fs::path("b.jpg")}, kTaken);
    Check(sources.size() == 2 && sources[0].camera == "CAM-A" && sources[1].camera == "CAM-B" && sources[0].original == fs::path("a.jpg") &&
        sources[1].original == fs::path("b.jpg") && !sources[0].profile && !sources[1].profile && sources[0].taken == kTaken && sources[1].taken == kTaken &&
        sources[0].sha256.empty() && sources[0].bytes == 0, "the sources of a pair with no condition");

    Lines log;
    MatTiltBoard board(log.Sink());
    board.Queue(TwoSources(kTaken, false));
    FakeMeasure measure;
    board.Queue(TwoSources(kTaken));
    RunToTheEnd(board, measure);
    const auto lines = log.Taken();
    Check(lines.size() >= 4, "a line per camera for the pair without settings and a line per measurement");
    for (const auto& line : lines) {
        Check(line.find('\\') == std::string::npos && line.find('/') == std::string::npos && line.find("original") == std::string::npos &&
            line.find("jpg") == std::string::npos, "the log line holds no path: " + line);
        for (const unsigned char c : line) Check(c >= 0x20 && c <= 0x7e, "the log line is printable ASCII: " + line);
    }
    Check(lines.front() == "mat_tilt camera=CAM-A refusal=not_run state=not_measured direction=none reason=no_settings", "the line of a pair without settings");
    const auto line = MatTiltLogLine("CAM-A", Value(2.0, 0.0, 2.0));
    Check(line.rfind("mat_tilt camera=CAM-A refusal=none tilt_deg=2 lean_screen=0,2 state=tilted direction=down reason=none", 0) == 0, "the line of a value: " + line);
}

// The board part of this unit reads no file of the repository other than the header it tests; what it must not name is read from its text.
std::string ReadText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void TestBoardHeaderReadsNoDecision(const fs::path& root) {
    const auto text = ReadText(root / "src/phase0/include/a0/phase0/experimental/mat_tilt_board.hpp");
    // The part keeps the measurement for a person to read: it includes nothing of the composite, the registration, the position, the
    // capture, the settings or the calibration, and it holds no conditional compilation and no name the agent forbids.
    for (const char* name : {"wpd_camera_agent_v3_capture.hpp", "wpd_camera_agent_v3_session.hpp", "live_registration_runtime.hpp", "live_placement.hpp",
            "confirmed_position.hpp", "capture_registration.hpp", "still_review.hpp", "wpd_product_capture_gate.hpp", "camera_hold.hpp",
            "d810_settings", "recalibration", "agent_stage2_composite.hpp"})
        Check(text.find(name) == std::string::npos, std::string("the board does not include ") + name);
    Check(text.find("#if") == std::string::npos && text.find("_override") == std::string::npos, "the board holds no #if and no name ending in _override");
}
// ---------------------------------------------------------------------------------------------------------------------------
// Part 2, the session (wpd_camera_agent_v3_session.hpp): what a capture hands the session, what the level row says, and that no
// decision reads it. The stage 2 session is a fake that gives the newest level of each camera and walks the Live states a capture goes
// through; the measuring is the made-up function again.

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');
using Code = WpdAgentV3PressCode;
using Press = WpdAgentV3Press;

class Sandbox final {
public:
    Sandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory_ = parent_ / ("a0-agent-photo-tilt-" + std::to_string(stamp));
        Check(fs::create_directory(directory_), "test storage is exclusive");
        records::test_seam::SetKnownFolderBase(directory_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        if (directory_.parent_path() == parent_ && directory_.filename().native().starts_with(L"a0-agent-photo-tilt-")) {
            std::error_code ignored;
            fs::remove_all(directory_, ignored);
        }
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

private:
    fs::path parent_;
    fs::path directory_;
};

struct FakeLive {
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    WpdAgentV2Placement placement;
    bool start_allowed{true};
    bool finish_live_close{};
    // A restart leaves the cameras on their way up (Starting) until the test says they run.
    bool restart_stays_starting{};
    // Called when stage 2 is closed (the session's StopAndClose reaches it).
    std::function<void()> on_close;
    std::vector<std::pair<std::string, std::optional<D810LevelSample>>> levels{{"CAM-A", std::nullopt}, {"CAM-B", std::nullopt}};
};

class FakeStage2 final {
public:
    explicit FakeStage2(FakeLive& live) : live_(live) {}
    std::vector<std::string> RegisteredAliases() { return kAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() {
        return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}};
    }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        WpdAgentV2StatePayload state;
        for (const auto& alias : kAliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = live_.camera;
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = live_.camera == WpdAgentCameraState::Live;
        state.presses = {{WpdAgentV2Press::StartLive, live_.start_allowed, live_.start_allowed ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.placement = live_.placement;
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool Press(const WpdAgentV2Request& request) {
        if (request.press == WpdAgentV2Press::StopLive && live_.camera == WpdAgentCameraState::Live) {
            live_.camera = WpdAgentCameraState::Stopping;
            live_.start_allowed = false;
            return true;
        }
        if (request.press == WpdAgentV2Press::StartLive && live_.start_allowed) {
            live_.camera = live_.restart_stays_starting ? WpdAgentCameraState::Starting : WpdAgentCameraState::Live;
            live_.start_allowed = false;
            return true;
        }
        return false;
    }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) { return WpdAgentV2Rejection::LiveViewFrameUnavailable; }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return WpdAgentV2Rejection::CompositeFrameUnavailable; }
    std::vector<std::pair<std::string, std::optional<D810LevelSample>>> NewestLevelSamples() { return live_.levels; }
    void Tick() {
        if (live_.finish_live_close && live_.camera == WpdAgentCameraState::Stopping) {
            live_.camera = WpdAgentCameraState::Stopped;
            live_.start_allowed = true;
        }
    }
    void RequestStop() {}
    void StopAndClose() {
        if (live_.on_close) live_.on_close();
    }

    FakeLive& live_;
};

using Session = WpdCameraAgentV3Session<FakeStage2>;

// The two originals of a pair as a capture would hand them over: the profile is made up (the measuring is a function of the test).
std::vector<MatTiltSource> PairSources(bool with_profile = true) { return TwoSources(Clock::now(), with_profile); }

class Rig {
public:
    // `measure` empty: the session is given no measuring (the dormant form).
    explicit Rig(MatTiltMeasureOne measure = {}, MatTiltLowPriority low = {}) : root_(records::TrustedRecordRoot::ForKnownFolder()) {
        boundaries_ = std::make_unique<WpdAgentStage3Boundaries<FakeStage2>>(WpdAgentStage3Boundaries<FakeStage2>{root_, [] { return kRegistration; }});
        auto& b = *boundaries_;
        b.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
        b.capture_ready = [](FakeStage2&) { return true; };
        b.capture_lifetime_permits = [] { return true; };
        b.freeze_capture = [this](FakeStage2&, const records::RunId& id, const std::vector<std::string>&, std::string_view,
            WpdAgentStillClock::time_point, std::uint32_t) {
            WpdAgentStillCaptureJob job;
            job.run = [this, run = id.Str()](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                ++captures_run;
                WpdAgentStillCaptureCompletion completion;
                completion.result.run_id = run;
                completion.result.kind = WpdAgentV3ResultKind::OriginalsOnly;
                completion.result.camera_side = WpdAgentV3CameraSide::Complete;
                completion.result.choices = {WpdAgentV3Choice::Retake, WpdAgentV3Choice::Calibrate};
                completion.result.rows = {{"result", "原画像を保存しました"}};
                completion.result.images = {{WpdAgentV3ImageRole::Original, "CAM-A", std::string(64, 'c'), 30},
                    {WpdAgentV3ImageRole::Original, "CAM-B", std::string(64, 'd'), 40}};
                completion.may_restart = true;
                completion.mat_tilt_sources = sources_of_the_capture;
                return completion;
            };
            job.finish = [](const WpdAgentStillCaptureCompletion&) {};
            return std::optional{std::move(job)};
        };
        b.before_capture_restart = [] {};
        b.measure_mat_tilt = std::move(measure);
        b.mat_tilt_low_priority = std::move(low);
        b.mat_tilt_log = lines_.Sink();
        session_ = std::make_unique<Session>(*boundaries_, live);
        // The first root asks for the acknowledgement of its hold; the cameras run.
        const auto state = StatePayload();
        Check(state.holds.size() == 1, "the new root holds once");
        WpdAgentV3Request release;
        release.operation = WpdAgentV3Operation::Press;
        release.press = Press::ReleaseCameraHold;
        release.seen_hold_serial = state.holds.front().hold_serial;
        Check(!session_->Press(release), "the hold of the new root is released");
        live.camera = WpdAgentCameraState::Live;
        live.start_allowed = false;
        Check(StatePayload().capture.allowed.allowed, "a capture is allowed");
    }
    ~Rig() {
        try { session_->StopAndClose(); } catch (...) {}
    }

    WpdAgentV3StatePayload StatePayload() {
        auto answer = session_->State();
        const auto* state = std::get_if<WpdAgentV3StatePayload>(&answer);
        Check(state != nullptr, "the session says its state (the pipe agreement accepts it)");
        return *state;
    }
    std::optional<Code> PressNow(Press press, std::uint32_t seen = 0) {
        WpdAgentV3Request request;
        request.operation = WpdAgentV3Operation::Press;
        request.press = press;
        request.seen_serial = seen;
        return session_->Press(request);
    }
    // Ticks until `done` holds (at most two seconds).
    template <class Done>
    bool TickUntil(Done&& done) {
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{2}; std::chrono::steady_clock::now() < end;) {
            session_->Tick();
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return done();
    }
    // A capture from the press to its end: the cameras close, the worker gives its completion, the session restarts the cameras.
    void CaptureToItsEnd(std::vector<MatTiltSource> sources) {
        sources_of_the_capture = std::move(sources);
        const auto before = captures_run.load();
        Check(!PressNow(Press::CapturePair), "the capture press is taken");
        live.finish_live_close = true;
        Check(TickUntil([&] { return captures_run.load() > before && StatePayload().capture.status == WpdAgentV3CaptureStatus::Ended; }),
            "the capture ends");
        live.finish_live_close = false;
    }

    FakeLive live;
    std::atomic<unsigned> captures_run{};
    std::vector<MatTiltSource> sources_of_the_capture;
    Lines lines_;
    Session& session() { return *session_; }

private:
    Sandbox sandbox_;
    records::TrustedRecordRoot root_;
    std::unique_ptr<WpdAgentStage3Boundaries<FakeStage2>> boundaries_;
    std::unique_ptr<Session> session_;
};

WpdAgentV3PhotoTilt TiltOf(Rig& rig, const char* alias) {
    for (const auto& entry : rig.StatePayload().level)
        if (entry.alias == alias) return entry.photo_tilt;
    throw std::runtime_error("no level row");
}

bool HasTimeOfDay(const std::string& text) {
    for (std::size_t i = 1; i + 2 < text.size(); ++i)
        if (text[i] == ':' && text[i - 1] >= '0' && text[i - 1] <= '9' && text[i + 1] >= '0' && text[i + 1] <= '9' && text[i + 2] >= '0' && text[i + 2] <= '9') return true;
    return false;
}

// The mapping from a record to the level row: every state, the eight arrows, the words, and what the pipe allows.
void TestRowOfARecord() {
    using Figure = WpdAgentV3PhotoTiltFigure;
    using State = WpdAgentV3PhotoTiltState;
    namespace detail = a0::phase0::experimental::wpd_agent_v3_session_detail;
    const auto record_of = [](const mtd::MatTiltResult& result, bool stale = false) {
        mtd::MatTiltRecord record;
        const auto token = mtd::BeginMatTilt(record);
        mtd::SettleMatTilt(record, result, kTaken, token);
        if (stale) mtd::MarkMatTiltMoved(record);
        return record;
    };
    // None: never measured; measuring with no value before it.
    {
        mtd::MatTiltRecord never;
        const auto row = detail::PhotoTiltOf(never, kNow);
        Check(row.state == State::None && row.figure == Figure::None && !row.old && row.text.empty(), "never measured: none, no words");
        mtd::MatTiltRecord measuring;
        (void)mtd::BeginMatTilt(measuring);
        const auto running = detail::PhotoTiltOf(measuring, kNow);
        Check(running.state == State::None && running.text.empty(), "measuring with no value before: none, no words");
    }
    // Refused: no settings, and the other reasons; one line or two.
    {
        mtd::MatTiltRecord none;
        const auto token = mtd::BeginMatTilt(none);
        mtd::SettleMatTilt(none, mtd::MatTiltRefused(mtd::MatTiltReason::no_settings), kTaken, token);
        const auto row = detail::PhotoTiltOf(none, kNow);
        Check(row.state == State::Refused && row.figure == Figure::None && !row.old && row.text.size() == 1 &&
            row.text[0] == "傾き: 校正の設定が無いので測れません", "no settings: refused, one line");
        mtd::MatTiltRecord too_small;
        const auto token2 = mtd::BeginMatTilt(too_small);
        mtd::SettleMatTilt(too_small, mtd::MatTiltRefused(mtd::MatTiltReason::mat_too_small), kTaken, token2);
        const auto row2 = detail::PhotoTiltOf(too_small, kNow);
        Check(row2.state == State::Refused && row2.text.size() == 2 && row2.text[0] == "傾き: この写真では測れませんでした", "mat too small: refused, two lines");
    }
    // Parallel: a dot. Tilted and beyond: the arrow of the side the lens leans to, for the eight sides.
    {
        const auto row = detail::PhotoTiltOf(record_of(Value(0.25, 0.25, 0.0).result), kNow);
        Check(row.state == State::Parallel && row.figure == Figure::Dot && !row.old && row.text.size() == 2, "parallel: a dot");
    }
    struct Lean {double x, y; Figure figure;};
    const std::vector<Lean> leans{{0, -1, Figure::ArrowUp}, {1, -1, Figure::ArrowUpRight}, {1, 0, Figure::ArrowRight}, {1, 1, Figure::ArrowDownRight},
        {0, 1, Figure::ArrowDown}, {-1, 1, Figure::ArrowDownLeft}, {-1, 0, Figure::ArrowLeft}, {-1, -1, Figure::ArrowUpLeft}};
    for (const auto& lean : leans) {
        const auto tilted = detail::PhotoTiltOf(record_of(Value(2.0, lean.x * 2.0, lean.y * 2.0).result), kNow);
        Check(tilted.state == State::Tilted && tilted.figure == lean.figure && !tilted.old, "tilted: the arrow of its side");
        const auto beyond = detail::PhotoTiltOf(record_of(Value(5.0, lean.x * 5.0, lean.y * 5.0).result), kNow);
        Check(beyond.state == State::Beyond && beyond.figure == lean.figure, "beyond: the arrow of its side");
    }
    // Old: the mark of the body, and nothing else; a measured value that is old keeps its state and its arrow.
    {
        const auto row = detail::PhotoTiltOf(record_of(Value(2.0, 0.0, 2.0).result, true), kNow);
        Check(row.old && row.state == State::Tilted && row.figure == Figure::ArrowDown && row.text[0].rfind("傾き（古い）: ", 0) == 0, "old: the body's mark");
        const auto late = detail::PhotoTiltOf(record_of(Value(2.0, 0.0, 2.0).result), kTaken + std::chrono::hours{5});
        Check(!late.old && late.text[1].find("1 時間より前の写真で測りました") != std::string::npos, "the passing of time alone does not make a value old");
    }
    // A refusal after a value: the value stays, with the words that say why.
    {
        auto record = record_of(Value(2.0, 0.0, 2.0).result);
        const auto token = mtd::BeginMatTilt(record);
        mtd::SettleMatTilt(record, mtd::MatTiltRefused(mtd::MatTiltReason::lines_unreadable), kNow, token);
        const auto row = detail::PhotoTiltOf(record, kNow);
        Check(row.state == State::Tilted && row.figure == Figure::ArrowDown && row.text.size() == 2 &&
            row.text[1].find("前の値（12 分前の写真）のままです") != std::string::npos, "a refusal after a value keeps the value");
    }
    // What the pipe allows: every row of every state is a sentence of the display (no time of day, no camera alias, no path).
    for (int minutes = 0; minutes <= 130; minutes += 13) {
        for (const auto& lean : leans) {
            for (const double tilt : {0.25, 0.53, 2.0, 3.54, 5.0}) {
                auto record = record_of(Value(tilt, lean.x * tilt, lean.y * tilt).result);
                mtd::NoteMatTiltCapture(record);
                for (int kind = 0; kind < 3; ++kind) {
                    auto shown = record;
                    if (kind == 1) mtd::MarkMatTiltMoved(shown);
                    if (kind == 2) (void)mtd::BeginMatTilt(shown);
                    const auto row = detail::PhotoTiltOf(shown, kTaken + std::chrono::minutes{minutes});
                    Check(!row.text.empty() && row.text.size() <= kWpdAgentV3MaxPhotoTiltLines, "a value has one or two lines");
                    for (const auto& line : row.text) {
                        Check(IsWpdAgentV3DisplayText(line) && !HasTimeOfDay(line), "a line is a sentence of the display and holds no time of day");
                    }
                }
            }
        }
    }
}

// #463 stage 2: the row of a camera whose picture is turned on the screen by k quarter turns. k = 0 is the row as before, field for field.
// For k = 1, 2, 3 the arrow and the words of the side are the ones of the lean turned by k (clockwise on the screen: up becomes right for
// k = 1), and nothing else changes: the state, the old mark and the numbers are the measurement's. A turn does not make a value old.
void TestRowOfATurnedPicture() {
    using State = WpdAgentV3PhotoTiltState;
    namespace detail = a0::phase0::experimental::wpd_agent_v3_session_detail;
    namespace m2 = a0::m2::experimental;
    const auto record_of = [](const mtd::MatTiltResult& result, bool stale = false) {
        mtd::MatTiltRecord record;
        const auto token = mtd::BeginMatTilt(record);
        mtd::SettleMatTilt(record, result, kTaken, token);
        if (stale) mtd::MarkMatTiltMoved(record);
        return record;
    };
    const auto same = [](const auto& a, const auto& b) { return a.state == b.state && a.figure == b.figure && a.old == b.old && a.text == b.text; };
    struct Lean {double x, y;};
    const std::vector<Lean> leans{{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
    for (const bool stale : {false, true}) {
        for (const auto& lean : leans) {
            for (const double tilt : {0.25, 2.0, 5.0}) {
                const auto record = record_of(Value(tilt, lean.x * tilt, lean.y * tilt).result, stale);
                const auto before = detail::PhotoTiltOf(record, kNow);
                Check(same(detail::PhotoTiltOf(record, kNow, m2::QuarterTurns{}), before), "k = 0: the row is the row as before, field for field");
                for (int k = 1; k < 4; ++k) {
                    const auto turns = m2::QuarterTurns::Of(k);
                    const auto turned = m2::TurnVector(a0::m2::render::Point{lean.x * tilt, lean.y * tilt}, turns);
                    const auto expected = detail::PhotoTiltOf(record_of(Value(tilt, turned.x, turned.y).result, stale), kNow);
                    const auto row = detail::PhotoTiltOf(record, kNow, turns);
                    Check(same(row, expected), "k = " + std::to_string(k) + ": the row of the lean turned by k on the screen");
                    Check(row.state == before.state && row.old == before.old, "a turn keeps the state and the old mark of the measurement");
                    if (before.state == State::Tilted || before.state == State::Beyond) {
                        Check(row.figure != before.figure && row.text != before.text, "a turn moves the arrow and the words of the side");
                    }
                }
            }
        }
    }
    // Up on the stored picture is right on the screen after one quarter turn clockwise.
    const auto up = record_of(Value(2.0, 0.0, -2.0).result);
    Check(detail::PhotoTiltOf(up, kNow, m2::QuarterTurns::Of(1)).figure == WpdAgentV3PhotoTiltFigure::ArrowRight &&
              detail::PhotoTiltOf(up, kNow, m2::QuarterTurns::Of(2)).figure == WpdAgentV3PhotoTiltFigure::ArrowDown &&
              detail::PhotoTiltOf(up, kNow, m2::QuarterTurns::Of(3)).figure == WpdAgentV3PhotoTiltFigure::ArrowLeft,
        "up turns to right, down and left for one, two and three quarter turns");
}

void TestDormantWithoutAMeasuring() {
    Rig rig;
    rig.CaptureToItsEnd(PairSources());
    for (int i = 0; i < 20; ++i) rig.session().Tick();
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        const auto row = TiltOf(rig, alias);
        Check(row.state == WpdAgentV3PhotoTiltState::None && row.figure == WpdAgentV3PhotoTiltFigure::None && !row.old && row.text.empty(),
            "no measuring from the boundaries: every row is none with no words");
    }
    Check(rig.lines_.Taken().empty(), "nothing is measured and nothing is logged");
}

void TestOnePairOneMeasurement() {
    FakeMeasure measure;
    measure.tilt = 2.0;
    Rig rig(measure.Function());
    Check(TiltOf(rig, "CAM-A").state == WpdAgentV3PhotoTiltState::None, "before any capture: none");
    rig.CaptureToItsEnd(PairSources());
    Check(rig.TickUntil([&] { return TiltOf(rig, "CAM-B").state != WpdAgentV3PhotoTiltState::None; }), "the pair is measured after the capture");
    for (const char* alias : {"CAM-A", "CAM-B"}) {
        const auto row = TiltOf(rig, alias);
        Check(row.state == WpdAgentV3PhotoTiltState::Tilted && row.figure == WpdAgentV3PhotoTiltFigure::ArrowDown && !row.old && row.text.size() == 2 &&
            row.text[0] == "傾き: 映像の下の方へ 約 2.0°" && row.text[1] == "補正できる範囲（3.5°）の内です。1 分以内の写真で測りました",
            "the row says the value, the direction and how long ago");
    }
    Check(measure.calls == 2, "each original is measured once");
    // Never again for the same pair, however long the session runs.
    for (int i = 0; i < 200; ++i) rig.session().Tick();
    Check(measure.calls == 2, "no measurement on a timer");
    // The next pair is measured once more.
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    rig.CaptureToItsEnd(PairSources());
    Check(rig.TickUntil([&] { return measure.calls == 4; }), "the next pair is measured");
    for (int i = 0; i < 100; ++i) rig.session().Tick();
    Check(measure.calls == 4, "again once per pair");
    // Every line of the log holds no path.
    for (const auto& line : rig.lines_.Taken()) Check(line.find('\\') == std::string::npos && line.find('/') == std::string::npos, "no path in the log: " + line);
}

void TestHeldBackWhileTheHostIsNotReady() {
    FakeMeasure measure;
    unsigned low_steps = 0;
    Rig rig(measure.Function(), [&](const std::function<void()>& run) {
        ++low_steps;
        run();
    });
    rig.live.restart_stays_starting = true;
    rig.CaptureToItsEnd(PairSources());
    // The cameras are on their way up: nothing is measured, however many ticks pass; the rows stay none.
    for (int i = 0; i < 50; ++i) rig.session().Tick();
    Check(measure.calls == 0 && TiltOf(rig, "CAM-A").state == WpdAgentV3PhotoTiltState::None, "no measurement while a Live view is on its way up");
    // A second capture runs while the first pair waits: still nothing, and the second pair replaces the first.
    rig.live.camera = WpdAgentCameraState::Live;
    rig.live.start_allowed = false;
    rig.live.restart_stays_starting = false;
    rig.sources_of_the_capture = PairSources();
    Check(!rig.PressNow(Press::CapturePair), "a second capture is taken");
    for (int i = 0; i < 20; ++i) rig.session().Tick();
    Check(measure.calls == 0, "no measurement while a capture waits or runs");
    rig.live.finish_live_close = true;
    Check(rig.TickUntil([&] { return rig.StatePayload().capture.status == WpdAgentV3CaptureStatus::Ended; }), "the second capture ends");
    Check(rig.TickUntil([&] { return measure.calls >= 2; }), "the waiting pair is measured once the cameras run");
    for (int i = 0; i < 100; ++i) rig.session().Tick();
    Check(measure.calls == 2 && low_steps == 1, "the second pair replaced the first: two originals measured, through the host's step once");
}

void TestNoSettingsAndRefusals() {
    {
        FakeMeasure measure;
        Rig rig(measure.Function());
        rig.CaptureToItsEnd(PairSources(false));
        const auto row = TiltOf(rig, "CAM-A");
        Check(row.state == WpdAgentV3PhotoTiltState::Refused && row.text.size() == 1 && row.text[0] == "傾き: 校正の設定が無いので測れません",
            "a pair without settings says why at once");
        for (int i = 0; i < 30; ++i) rig.session().Tick();
        Check(measure.calls == 0, "a pair without settings is not measured");
    }
    {
        FakeMeasure measure;
        measure.throws = true;
        Rig rig(measure.Function());
        rig.CaptureToItsEnd(PairSources());
        Check(rig.TickUntil([&] { return TiltOf(rig, "CAM-A").state == WpdAgentV3PhotoTiltState::Refused; }), "a measuring that fails says its picture could not be read");
        const auto row = TiltOf(rig, "CAM-A");
        Check(row.text.size() == 2 && row.text[0] == "傾き: この写真では測れませんでした", "the words of a picture that could not be read");
    }
}

// The measured value is shown and decides nothing: with a value far beyond the range, the state, the answer to a capture press, the rows
// of the presses and the placement are what they are with no value.
struct Decisions {
    bool allowed{};
    std::optional<Code> code;
    std::string reason;
    std::vector<std::tuple<Press, bool, std::string>> presses;
    WpdAgentV3PlacementSource source{};
    std::uint32_t serial{};
    std::size_t holds{};
    WpdAgentV3SettingsStatus settings{};
    bool operator==(const Decisions&) const = default;
};

Decisions DecisionsOf(Rig& rig) {
    const auto state = rig.StatePayload();
    Decisions d;
    d.allowed = state.capture.allowed.allowed;
    d.code = state.capture.allowed.code;
    d.reason = state.capture.allowed.reason;
    for (const auto& press : state.presses) d.presses.emplace_back(press.press, press.allowed, press.reason);
    d.source = state.placement.source;
    d.serial = state.placement.serial;
    d.holds = state.holds.size();
    d.settings = state.settings.status;
    return d;
}

struct Outcome {
    Decisions decisions;
    WpdAgentV3PhotoTiltState tilt_state{};
    std::optional<Code> answer_to_a_capture_press;
};

// One rig at a time: the root of the records is one per process in a test.
Outcome RunWithTilt(bool measuring, double tilt) {
    FakeMeasure with;
    with.tilt = tilt;
    Rig rig(measuring ? with.Function() : MatTiltMeasureOne{});
    rig.CaptureToItsEnd(PairSources());
    if (measuring) Check(rig.TickUntil([&] { return TiltOf(rig, "CAM-A").state != WpdAgentV3PhotoTiltState::None; }), "the value is shown");
    for (int i = 0; i < 20; ++i) rig.session().Tick();
    Outcome outcome;
    outcome.decisions = DecisionsOf(rig);
    outcome.tilt_state = TiltOf(rig, "CAM-A").state;
    // A capture press with a stale serial: the answer is the same whatever the picture says.
    outcome.answer_to_a_capture_press = rig.PressNow(Press::CapturePair, 7);
    return outcome;
}

void TestTheValueDecidesNothing() {
    const auto dormant = RunWithTilt(false, 0.0);
    Check(dormant.tilt_state == WpdAgentV3PhotoTiltState::None, "the session with no measuring says none");
    for (const double tilt : {0.1, 2.0, 80.0}) {
        const auto measured = RunWithTilt(true, tilt);
        Check(measured.tilt_state != WpdAgentV3PhotoTiltState::None, "the value is in the row");
        Check(measured.decisions == dormant.decisions,
            "the value decides nothing: the answer to a capture, the presses and the placement are those of a session with no value");
        Check(measured.answer_to_a_capture_press == dormant.answer_to_a_capture_press, "a capture press is answered the same");
    }
}

void TestBodyLevelMarksTheRowOld() {
    FakeMeasure measure;
    Rig rig(measure.Function());
    rig.CaptureToItsEnd(PairSources());
    Check(rig.TickUntil([&] { return TiltOf(rig, "CAM-A").state == WpdAgentV3PhotoTiltState::Tilted; }), "the value is shown");
    Check(!TiltOf(rig, "CAM-A").old && !TiltOf(rig, "CAM-B").old, "a fresh value is not old");
    // A body that does not say near horizontal changes nothing.
    rig.live.levels = {{"CAM-A", Sample(true, false)}, {"CAM-B", std::nullopt}};
    for (int i = 0; i < 5; ++i) rig.session().Tick();
    Check(!TiltOf(rig, "CAM-A").old, "a body that points down does not mark old");
    // A body that says near horizontal marks its own camera's row old.
    rig.live.levels = {{"CAM-A", Sample(true, true)}, {"CAM-B", std::nullopt}};
    rig.session().Tick();
    const auto a = TiltOf(rig, "CAM-A");
    Check(a.old && a.state == WpdAgentV3PhotoTiltState::Tilted && a.figure == WpdAgentV3PhotoTiltFigure::ArrowDown && a.text[0].rfind("傾き（古い）: ", 0) == 0,
        "the row of that camera is old, with its value");
    Check(!TiltOf(rig, "CAM-B").old, "the other camera's row is not");
    // The old mark stays after the body points down again, until the next measurement.
    rig.live.levels = {{"CAM-A", Sample(true, false)}, {"CAM-B", std::nullopt}};
    for (int i = 0; i < 5; ++i) rig.session().Tick();
    Check(TiltOf(rig, "CAM-A").old, "the mark stays until the next measurement");
}

// The ending closes the cameras before it waits for the measuring: a measuring that has not ended does not hold the close back (the close
// budget of the capture is counted from the end of stage 2's close, and the measuring never uses a camera). The measuring here stays
// inside its function until the test lets it go.
struct HeldMeasure {
    std::atomic<bool> entered{false};
    std::atomic<bool> open{false};
    MatTiltMeasureOne Function() {
        return [this](const MatTiltSource&) {
            entered = true;
            while (!open) std::this_thread::sleep_for(std::chrono::milliseconds{1});
            return Value(2.0, 0.0, 2.0);
        };
    }
};

// Lets go of the measuring when it leaves its scope, so a failed check does not leave the rig waiting for it for ever.
struct LetGo {
    std::atomic<bool>& open;
    ~LetGo() { open = true; }
};

// Joins the thread when it leaves its scope.
struct Joiner {
    std::thread& thread;
    ~Joiner() { if (thread.joinable()) thread.join(); }
};

void TestEndClosesTheCamerasBeforeWaitingForTheMeasuring() {
    // Declared before the rig: the rig's own ending still calls `on_close`.
    HeldMeasure measure;
    std::atomic<bool> closed{false};
    std::atomic<bool> ended{false};
    Rig rig(measure.Function());
    rig.live.on_close = [&] { closed = true; };
    std::thread ending;
    const Joiner joiner{ending};
    const LetGo let_go{measure.open};
    rig.CaptureToItsEnd(PairSources());
    Check(rig.TickUntil([&] { return measure.entered.load(); }), "the measuring has started and has not ended");
    ending = std::thread([&] {
        try { rig.session().StopAndClose(); } catch (...) {}
        ended = true;
    });
    // The close of stage 2 is made while the measuring is still running.
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{2}; !closed && std::chrono::steady_clock::now() < end;)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    Check(closed.load(), "stage 2 is closed while the measuring has not ended");
    Check(!ended.load(), "the ending waits for the measuring after the close");
    measure.open = true;
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{2}; !ended && std::chrono::steady_clock::now() < end;)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    Check(ended.load(), "the ending ends once the measuring has ended");
}

// The text of a function (its braces balanced) that starts at `signature` in `text`; empty when it is not there.
std::string FunctionText(const std::string& text, const std::string& signature) {
    const auto at = text.find(signature);
    if (at == std::string::npos) return {};
    const auto open = text.find('{', at);
    if (open == std::string::npos) return {};
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        if (text[i] == '{') ++depth;
        if (text[i] == '}' && --depth == 0) return text.substr(at, i - at + 1);
    }
    return {};
}

bool MentionsTheTilt(const std::string& text) {
    for (const char* word : {"mat_tilt", "MatTilt", "PhotoTilt", "photo_tilt", "grid_sheet_tilt"})
        if (text.find(word) != std::string::npos) return true;
    return false;
}

// The measurement is shown, never used: the functions that decide (the capture press, the presses, the holds, the settings, the
// composite and the position) do not name it. A function of the session that does must be one that only shows it or runs its steps.
void TestSourceKeepsTheValueApartFromEveryDecision(const fs::path& root) {
    const fs::path headers = root / "src/phase0/include/a0/phase0/experimental";
    const auto text_of = [&](const char* name) { return ReadText(headers / name); };
    const auto session = text_of("wpd_camera_agent_v3_session.hpp");
    for (const char* signature : {"std::optional<Code> CaptureRefusal(", "bool CanStopCapture()", "std::optional<Code> BeginCapture(", "WpdAgentCaptureCloseProgress CaptureClosed()",
            "void AdvanceCapture()", "std::optional<Code> ReturnRefusal(", "static std::optional<Code> ReleaseAvailability(", "bool SettingsWriteBlocked()",
            "static std::optional<Code> ApprovalAvailability(", "std::optional<Code> Approve(", "WpdAgentV3Settings Settings(", "std::optional<WpdAgentV3PressCode> Press(",
            "void ObservePreflightSettings("}) {
        const auto body = FunctionText(session, signature);
        Check(!body.empty(), std::string("the session still has ") + signature);
        Check(!MentionsTheTilt(body), std::string("a decision of the session does not name the tilt: ") + signature);
    }
    // The ending: stage 2 is closed first, then the measuring is waited for.
    const auto ending = FunctionText(session, "void StopAndClose()");
    const auto closes = ending.find("stage2_.StopAndClose()");
    const auto waits = ending.find("mat_tilt_.Wait()");
    Check(closes != std::string::npos && waits != std::string::npos && closes < waits, "the ending closes stage 2 before it waits for the measuring");
    // State: the tilt is named on one line only, the line that makes the level rows.
    const auto state = FunctionText(session, "std::variant<WpdAgentV3StatePayload, WpdAgentV3Rejection> State()");
    Check(!state.empty(), "the session still has State");
    std::istringstream lines(state);
    unsigned named = 0;
    for (std::string line; std::getline(lines, line);) {
        if (!MentionsTheTilt(line)) continue;
        ++named;
        Check(line.find("state.level.push_back") != std::string::npos, "State names the tilt only where it makes the level rows");
    }
    Check(named == 1, "State names the tilt once");
    // FinishCapture: the sources go to the board and nowhere else; the result of the capture does not read them.
    const auto finish = FunctionText(session, "void FinishCapture(");
    Check(!finish.empty(), "the session still has FinishCapture");
    std::istringstream finish_lines(finish);
    for (std::string line; std::getline(finish_lines, line);) {
        if (!MentionsTheTilt(line)) continue;
        Check(line.find("mat_tilt_sources") != std::string::npos || line.find("measure_mat_tilt") != std::string::npos || line.find("mat_tilt_.Queue") != std::string::npos,
            "FinishCapture only hands the sources to the board: " + line);
    }
    // The capture: only the end of RunWpdAgentStillCapture, inside the branch of a complete and published pair, makes the sources; the
    // composite, its record, the capture of the pair and the refusals never name the tilt. The same holds for the transaction that the pair
    // and the one-camera capture share (CaptureStillTransaction, where the body of CapturePair lives), for the entrance of one body
    // (CaptureOne) and for the one-camera capture itself (RunWpdAgentStillCaptureOne): a one-camera capture measures no tilt.
    const auto capture = text_of("wpd_camera_agent_v3_capture.hpp");
    for (const char* signature : {"inline void AddComposite(", "inline void Compose(", "inline VerifiedStillPair CapturePair(", "inline ResultReason CompositionRefusal(",
            "inline VerifiedStillPair CaptureStillTransaction(", "inline VerifiedStillPair CaptureOne(",
            "inline WpdAgentStillCaptureCompletion RunWpdAgentStillCaptureOne("}) {
        const auto body = FunctionText(capture, signature);
        Check(!body.empty(), std::string("the capture still has ") + signature);
        Check(!MentionsTheTilt(body), std::string("the capture of the pair does not name the tilt: ") + signature);
    }
    const auto run = FunctionText(capture, "inline WpdAgentStillCaptureCompletion RunWpdAgentStillCapture(");
    const std::string made_by = "completion.mat_tilt_sources = MatTiltSourcesOf(";
    const std::string branch = "if (ShouldMeasureTilt(request.purpose) && pair.complete && pair.published) {";
    const auto made = run.find(made_by);
    Check(made != std::string::npos && run.find(made_by, made + 1) == std::string::npos, "the sources are made once, at the end of the capture");
    const auto branch_at = run.rfind(branch, made);
    Check(branch_at != std::string::npos && made - branch_at < 400, "the sources are made only for a pair that is complete and published");
    // The sources are made in one place of the whole header, and the shared transaction and the one-camera path do not make them.
    std::size_t makers = 0;
    for (auto at = capture.find("MatTiltSourcesOf("); at != std::string::npos; at = capture.find("MatTiltSourcesOf(", at + 1)) ++makers;
    Check(makers == 1, "the capture header calls MatTiltSourcesOf once, in RunWpdAgentStillCapture");
    for (const char* signature : {"inline VerifiedStillPair CapturePair(", "inline VerifiedStillPair CaptureStillTransaction(", "inline VerifiedStillPair CaptureOne(",
            "inline WpdAgentStillCaptureCompletion RunWpdAgentStillCaptureOne("}) {
        const auto body = FunctionText(capture, signature);
        Check(!body.empty(), std::string("the capture still has ") + signature);
        Check(body.find("MatTiltSourcesOf(") == std::string::npos, std::string("the capture makes no tilt sources here: ") + signature);
    }
    // The parts that decide the composite, the position, the registration, the hold and the settings do not know the board.
    for (const char* name : {"live_registration_runtime.hpp", "live_placement.hpp", "agent_stage2_composite.hpp", "agent_stage2_condition.hpp", "agent_stage2_hand.hpp",
            "pair_review_registration.hpp", "wpd_product_capture_gate.hpp", "camera_hold.hpp", "capture_hold_signals.hpp", "wpd_camera_agent_v3_press_judge.hpp",
            "wpd_agent_paths.hpp", "capture_stage_text.hpp"})
        Check(!MentionsTheTilt(text_of(name)), std::string(name) + " does not name the tilt");
}
}   // namespace

int main(int argc, char** argv) {
    try {
        TestQueueAndOnePairOneMeasurement();
        TestOnlyTheNewestPairSettles();
        TestFailureLeavesNothingMeasuring();
        TestLowPriorityStep();
        TestWaitAndEnd();
        TestBodyLevelMarksOld();
        TestWordsSayHowLongAgoNeverTheTime();
        TestSourcesOfAPairAndTheLog();
        TestRowOfARecord();
        TestRowOfATurnedPicture();
        TestDormantWithoutAMeasuring();
        TestOnePairOneMeasurement();
        TestHeldBackWhileTheHostIsNotReady();
        TestNoSettingsAndRefusals();
        TestTheValueDecidesNothing();
        TestBodyLevelMarksTheRowOld();
        TestEndClosesTheCamerasBeforeWaitingForTheMeasuring();
        if (argc > 1) {
            TestBoardHeaderReadsNoDecision(fs::path(argv[1]));
            TestSourceKeepsTheValueApartFromEveryDecision(fs::path(argv[1]));
        }
        std::cout << "agent stage 3 photo tilt checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "agent stage 3 photo tilt check failed: " << error.what() << '\n';
        return 1;
    }
}
