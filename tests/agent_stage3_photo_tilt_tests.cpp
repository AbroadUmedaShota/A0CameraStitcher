// The tilt against the mat that the camera agent keeps and says (#440). Camera free, file free, window free, clock free: the measuring is
// a made-up function, and every moment is a made-up point of a steady clock.
//
// Part 1, the board (mat_tilt_board.hpp, the part the development preview uses as well): a pair capture is queued once; the measurement
// of a pair runs once, on a thread of its own, and only when the host says it may start; a pair queued meanwhile is not settled by the
// measurement before it; a measuring that fails leaves nothing "measuring"; a body that says near horizontal marks the value old; the
// words say how long ago, never the time of day; the log lines hold no path.
//
// -DSOURCE_ROOT is given as the first argument (the repository root), for the checks of the source text.

#include "a0/phase0/experimental/mat_tilt_board.hpp"

#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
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
        if (argc > 1) TestBoardHeaderReadsNoDecision(fs::path(argv[1]));
        std::cout << "agent stage 3 photo tilt checks passed: " << checks << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "agent stage 3 photo tilt check failed: " << error.what() << '\n';
        return 1;
    }
}
