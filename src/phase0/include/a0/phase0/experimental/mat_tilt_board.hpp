#pragma once

// The tilt against the mat (#440), without a window: the source of one measurement, the record of each camera, the pair that waits to be
// measured and the one that runs. The development preview and the camera agent use this one part. The words and the figure are
// grid_sheet_tilt_display.hpp's, and the measuring is grid_sheet_tilt.hpp's; this part only keeps the order of the work:
//   - a pair capture queues its two originals once (Queue). Nothing is measured from the live view, never again for the same pair
//     and never on a timer;
//   - a measurement starts when the host says it may (Advance): the host holds it back while a capture waits or runs and while a Live
//     view is still to run again, and it runs on one thread of its own, at the priority the host gives it;
//   - the record of each camera is kept across Live sessions and in memory only. `mutex` guards the board; the measuring thread, the
//     workers of the cameras and the host's own steps change it.
// Nothing of what is kept here feeds a composite, a registration, a confirmed position, a capture decision, a setting or a
// calibration. The measurement is for a person to read.
//
// The file and the decoding are the host's: `measure_one` reads the original and measures it (the window decodes it with WIC, the
// camera agent reads it through the verified reader of the still review). No window, no camera, no file here.

#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/grid_sheet_tilt.hpp"
#include "a0/m2/experimental/grid_sheet_tilt_display.hpp"
#include "a0/m2/optical_planner.hpp"
#include "a0/phase0/experimental/d810_live_frame.hpp"

#include <Windows.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <locale>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace a0::phase0::experimental {

namespace mat_tilt_board_detail {
namespace mtd = a0::m2::experimental::grid_sheet_tilt_display;
namespace mgst = a0::m2::experimental::grid_sheet_tilt;
}   // namespace mat_tilt_board_detail

// One original of a pair capture whose tilt against the mat is measured after the shot: the camera, the saved original and the profile of
// that camera in the condition the capture used (none: no v2 or v3 condition, nothing is measured), and the moment the pair was taken,
// from which the screen says how long ago the picture was taken. sha256 and bytes are the verified original's (a host that reads the file
// again checks them); the window leaves them empty.
struct MatTiltSource {
    std::string camera;
    std::filesystem::path original;
    std::optional<mat_tilt_board_detail::mgst::GridSheetProfile> profile;
    mat_tilt_board_detail::mtd::MatTiltClock::time_point taken{};
    std::string sha256;
    std::uint64_t bytes{};
};

// `pair`: the number of the newest pair queued for the camera (MatTiltBoard::Queue). Only a measurement of that pair settles the record, so
// a measurement of an earlier pair that is still running neither ends the "measuring" of a later one nor says its picture could not be read.
struct MatTiltCamera {
    std::string alias;
    mat_tilt_board_detail::mtd::MatTiltRecord record;
    std::uint64_t pair{};
};

// The pair waiting to be measured (it waits for the Live views to run again, and for a measurement before it) and the one running.
// `tokens`: per source, the body's moves when the pair was queued. `pair`: the number Queue gave the pair.
struct MatTiltJob {
    std::vector<MatTiltSource> sources;
    std::vector<std::uint64_t> tokens;
    std::uint64_t pair{};
};

using MatTiltMeasureOne = std::function<mat_tilt_board_detail::mtd::MatTiltMeasurement(const MatTiltSource&)>;
// Runs the function it is given at the priority the host wants (the window and the camera agent: the lowest). Empty: the function runs as it is.
using MatTiltLowPriority = std::function<void(const std::function<void()>&)>;

// The profile of each camera in the condition the capture used. The rig profile reader accepts only a camera model of
// 7360 x 4912 pictures (cameraModel.sensorWidthPixels and sensorHeightPixels, rig_profile_v2.cpp), and the binding does not carry
// the size, so the size of that model is the profile's picture size. A v1 condition, or none, has no profile: nothing is measured.
[[nodiscard]] inline std::vector<MatTiltSource> MatTiltSourcesOf(const a0::m2::experimental::FixedCompositeSelection& selection,
    const std::array<std::filesystem::path, 2>& originals, mat_tilt_board_detail::mtd::MatTiltClock::time_point taken) {
    namespace m2e = a0::m2::experimental;
    namespace mgst = mat_tilt_board_detail::mgst;
    const m2e::FixedCompositeProfileBinding* binding = nullptr;
    if (selection.loaded) {
        if (const auto* v2 = std::get_if<m2e::LoadedFixedCompositeConditionV2>(&*selection.loaded)) binding = &v2->profile;
        else if (const auto* v3 = std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded)) binding = &v3->profile;
    }
    std::vector<MatTiltSource> sources;
    for (std::size_t i = 0; i < originals.size(); ++i) {
        MatTiltSource source{i == 0 ? "CAM-A" : "CAM-B", originals[i], std::nullopt, taken, {}, 0};
        if (binding) source.profile = mgst::GridSheetProfile{i == 0 ? binding->parameters.camera_a : binding->parameters.camera_b,
            static_cast<std::uint32_t>(a0::m2::kD810SensorWidthPixels), static_cast<std::uint32_t>(a0::m2::kD810SensorHeightPixels)};
        sources.push_back(std::move(source));
    }
    return sources;
}

// One line per camera and measurement: numbers and codes only, no path and no pixel.
[[nodiscard]] inline std::string MatTiltLogLine(const std::string& camera, const mat_tilt_board_detail::mtd::MatTiltMeasurement& m) {
    namespace mtd = mat_tilt_board_detail::mtd;
    std::ostringstream line;
    line.imbue(std::locale::classic());
    // The refusal code is the one the component gave (MatTiltMeasurement::refusal_code): this part does not call the component's library.
    const std::string refusal = !m.outcome ? std::string("not_run") : !m.refusal_code.empty() ? m.refusal_code :
        m.outcome->refusal == mat_tilt_board_detail::mgst::GridSheetRefusal::none ? std::string("none") : std::string("unknown");
    line << "mat_tilt camera=" << camera << " refusal=" << refusal;
    if (m.outcome && m.outcome->tilt) {
        const auto& t = *m.outcome->tilt;
        line << " tilt_deg=" << t.tilt_deg << " lean_screen=" << t.lean_screen_deg.x << "," << t.lean_screen_deg.y;
    }
    line << " state=" << mtd::MatTiltStateCode(m.result.state) << " direction="
         << (m.result.direction ? mtd::MatTiltDirectionCode(*m.result.direction) : "none") << " reason=" << mtd::MatTiltReasonCode(m.result.reason);
    if (m.outcome) {
        const auto& e = m.outcome->evidence;
        line << " method_spread=" << e.method_spread_deg << " half_split=" << e.half_split_spread_deg << " visible=" << e.visible_fraction;
    }
    return line.str();
}

// The calling thread runs at the given priority while this lives, and gets the one it had back at the end, also when an exception
// leaves. std::async threads are reused for other work (the capture, a settings read, a calibration), so a thread must not be left lower.
class ScopedThreadPriority {
public:
    explicit ScopedThreadPriority(int priority) : thread_(GetCurrentThread()), previous_(GetThreadPriority(thread_)) {
        changed_ = previous_ != THREAD_PRIORITY_ERROR_RETURN && SetThreadPriority(thread_, priority) != FALSE;
    }
    ScopedThreadPriority(const ScopedThreadPriority&) = delete;
    ScopedThreadPriority& operator=(const ScopedThreadPriority&) = delete;
    ~ScopedThreadPriority() { if (changed_) SetThreadPriority(thread_, previous_); }

private:
    HANDLE thread_;
    int previous_;
    bool changed_{};
};

class MatTiltBoard {
public:
    using Record = mat_tilt_board_detail::mtd::MatTiltRecord;
    using Result = mat_tilt_board_detail::mtd::MatTiltResult;
    using Measurement = mat_tilt_board_detail::mtd::MatTiltMeasurement;
    using Clock = mat_tilt_board_detail::mtd::MatTiltClock;

    explicit MatTiltBoard(std::function<void(const std::string&)> log) : log_(std::move(log)) {}
    MatTiltBoard(const MatTiltBoard&) = delete;
    MatTiltBoard& operator=(const MatTiltBoard&) = delete;
    // The measurement that runs reads the board and the log: it is waited for before they go.
    ~MatTiltBoard() {
        try { Wait(); } catch (...) {}
    }

    // Public by their own names, as LiveHandLane's state: the window keeps references to them for its smokes.
    std::mutex mutex;
    std::vector<MatTiltCamera> board;
    std::uint64_t pairs{};   // how many pairs were queued; guarded by `mutex`
    std::optional<MatTiltJob> waiting;
    std::future<void> future;

    // The entry of `alias`, made when it is not there yet. `mutex` is held by the caller.
    MatTiltCamera& CameraLocked(const std::string& alias) {
        for (auto& entry : board) if (entry.alias == alias) return entry;
        board.push_back({alias, {}, 0});
        return board.back();
    }
    Record& RecordLocked(const std::string& alias) { return CameraLocked(alias).record; }
    [[nodiscard]] Record Snapshot(const std::string& alias) {
        std::lock_guard lock(mutex);
        for (const auto& entry : board) if (entry.alias == alias) return entry.record;
        return {};
    }
    void BodyMoved(const std::string& alias) {
        std::lock_guard lock(mutex);
        mat_tilt_board_detail::mtd::MarkMatTiltMoved(RecordLocked(alias));
    }
    // Called for each frame with the level header of that frame: a body that says near horizontal (the camera was taken off the rig or
    // turned a lot) marks a tilt measured before as old. Makes no number, and the body's values are not shown by it.
    void NoteBodyLevel(const std::string& alias, const std::optional<D810LevelSample>& level) {
        if (level && D810LevelPoseOf(*level) == D810LevelPose::near_horizontal) BodyMoved(alias);
    }

    // Settles the record of `camera` with a result of pair `pair` while that pair is still the newest one queued for the camera, and says
    // whether it did; a result of an earlier pair leaves the record to the later one. `measuring_only`: and only while the record measures.
    bool SettleOfPair(const std::string& camera, std::uint64_t pair, const Result& result, Clock::time_point taken, std::uint64_t token,
        bool measuring_only = false) {
        std::lock_guard lock(mutex);
        auto& entry = CameraLocked(camera);
        if (entry.pair != pair || (measuring_only && !entry.record.measuring)) return false;
        mat_tilt_board_detail::mtd::SettleMatTilt(entry.record, result, taken, token);
        return true;
    }
    // One measurement of pair `pair` ends: the camera's record takes the result with the moment the picture was taken (unless a later pair
    // was queued for the camera meanwhile), and the log gets its line.
    void SettleSource(const MatTiltSource& source, const Measurement& m, std::uint64_t token, std::uint64_t pair) {
        (void)SettleOfPair(source.camera, pair, m.result, source.taken, token);
        Log(MatTiltLogLine(source.camera, m));
    }

    // A pair capture saved its originals: its cameras say "measuring" at once (a camera without a profile says why at once), and the job
    // waits for Advance. The pair gets the next number and becomes the newest pair of its cameras. A pair that was waiting and not started
    // is replaced, also by a pair with nothing to measure (its cameras belong to the new pair, which has said why). Every camera counts the
    // capture (NoteMatTiltCapture): the words say how many captures came after its last value.
    void Queue(std::vector<MatTiltSource> sources) {
        namespace mtd = mat_tilt_board_detail::mtd;
        if (sources.empty()) return;
        MatTiltJob job;
        std::vector<std::string> lines;
        {
            std::lock_guard lock(mutex);
            job.pair = ++pairs;
            for (auto& source : sources) {
                auto& entry = CameraLocked(source.camera);
                entry.pair = job.pair;
                auto& record = entry.record;
                mtd::NoteMatTiltCapture(record);
                if (!source.profile) {
                    mtd::SettleMatTilt(record, mtd::MatTiltRefused(mtd::MatTiltReason::no_settings), source.taken, record.moves);
                    lines.push_back("mat_tilt camera=" + source.camera + " refusal=not_run state=not_measured direction=none reason=no_settings");
                    continue;
                }
                job.tokens.push_back(mtd::BeginMatTilt(record));
                job.sources.push_back(std::move(source));
            }
        }
        for (const auto& line : lines) Log(line);
        if (job.sources.empty()) waiting.reset();
        else waiting = std::move(job);
    }

    // Measures the job's originals one after the other and settles each camera's record with the token taken when the pair was queued, so
    // a body seen near horizontal since then marks the new value old.
    void MeasureSources(const MatTiltJob& job, const MatTiltMeasureOne& measure_one) {
        namespace mtd = mat_tilt_board_detail::mtd;
        for (std::size_t i = 0; i < job.sources.size(); ++i) {
            const auto& source = job.sources[i];
            Measurement m;
            if (!source.profile) m.result = mtd::MatTiltRefused(mtd::MatTiltReason::no_settings);
            else {
                try { m = measure_one(source); }
                catch (const std::exception&) {
                    m = Measurement{};
                    m.result = mtd::MatTiltRefused(mtd::MatTiltReason::picture_unreadable);
                }
            }
            SettleSource(source, m, i < job.tokens.size() ? job.tokens[i] : 0, job.pair);
        }
    }

    // What the measuring thread does with a job: `measure` runs through `low_priority` (the component's one helper thread runs at the
    // normal one), and whatever ends it (a COM start that fails, an exception from the measuring), no camera is left "measuring" for this
    // pair: a record this pair has not settled is settled as a picture that could not be read, and its value before stays. A camera a
    // later pair was queued for meanwhile is left to that pair: it keeps saying "measuring" until the later pair's measurement ends.
    void RunJob(const MatTiltJob& job, const std::function<void()>& measure, const MatTiltLowPriority& low_priority) {
        namespace mtd = mat_tilt_board_detail::mtd;
        try {
            if (low_priority) low_priority(measure);
            else measure();
        } catch (...) {
            Log("mat_tilt_thread_failed=1");
        }
        for (std::size_t i = 0; i < job.sources.size(); ++i) {
            const auto& source = job.sources[i];
            Measurement refused;
            refused.result = mtd::MatTiltRefused(mtd::MatTiltReason::picture_unreadable);
            if (SettleOfPair(source.camera, job.pair, refused.result, source.taken, i < job.tokens.size() ? job.tokens[i] : 0, true))
                Log(MatTiltLogLine(source.camera, refused));
        }
    }

    [[nodiscard]] bool Busy() { return future.valid() && future.wait_for(std::chrono::seconds(0)) != std::future_status::ready; }

    // Takes what the measuring thread could not catch itself (a log line or a settle after `measure` that throws) and logs it, never
    // throws it into the host's timer. Then starts the waiting job on one std::async when `may_start` and none runs: the host says
    // whether it may (no capture waits or runs, the window or the session does not end, both Live views run again or will not).
    void Advance(bool may_start, const MatTiltMeasureOne& measure_one, const MatTiltLowPriority& low_priority) {
        if (future.valid() && !Busy()) {
            try { future.get(); }
            catch (...) { Log("mat_tilt_thread_failed=1"); }
        }
        if (!may_start || !waiting || Busy()) return;
        auto job = std::move(*waiting);
        waiting.reset();
        {
            std::lock_guard lock(mutex);
            for (const auto& source : job.sources) {
                auto& entry = CameraLocked(source.camera);
                if (entry.pair == job.pair) entry.record.measuring = true;
            }
        }
        future = std::async(std::launch::async, [this, job = std::move(job), measure_one, low_priority] {
            RunJob(job, [&] { MeasureSources(job, measure_one); }, low_priority);
        });
    }

    // The host ends: the measurement that runs is waited for (it cannot be stopped, so this can take as long as one measurement).
    void Wait() {
        if (!future.valid()) return;
        future.wait();
        try { future.get(); }
        catch (...) { Log("mat_tilt_thread_failed=1"); }
    }

private:
    void Log(const std::string& line) const {
        if (log_) log_(line);
    }
    std::function<void(const std::string&)> log_;
};

}   // namespace a0::phase0::experimental
