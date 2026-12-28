#pragma once
// The composite lane of the stage 2 Camera Agent: every 80 ms it takes the newest pair of decoded live frames, draws the composite C with the
// functions the development preview draws it with (live_composite_frame.hpp), turns the picture into a JPEG through one function given by the
// host, and keeps the newest picture for the pipe. A second thread is the runtime's own worker (LiveRegistrationRuntime::Work), which bakes
// camera B's table again whenever the confirmed position P is to change, and estimates P from the frames when an estimate is asked for.
// The estimate is connected only when the host gives the lane the entrance of the estimate (Config::live_estimate): the worker then runs the
// estimator that every host makes the same way (MakeRuntimeLiveEstimator: the runtime's base plan and the condition's ranges) on the same reduced
// and oriented pair that C is drawn from (SnapshotReducedLivePair, LiveEstimatePairReady). When an estimate runs is the position machine's: once
// when the first Live session starts, once after the condition changed, once per press of the button, and once more in the next session when Live
// stopped while one ran; never by itself. Without an entrance (the stage 2 build) the worker is given LiveEstimatorNotConnected and a frame
// source that never has frames for it, and estimates nothing. The estimate reads only frames that the host already holds: nothing is sent to a
// body for it.
//
// What is drawn: C is drawn only with a plan whose table was baked for P (the plan the machine committed). While a new position waits to be
// baked, the picture drawn before stays and the view says that the picture is being drawn again. Every picture carries the serial of the P it
// was drawn with (placementSerial).
//
// What this header does not hold: a window, a camera, a pipe, a file, an environment variable, the encoder of the JPEG, the estimate itself or a
// thread priority of the system. The frames come from the host's functions (the cameras of the session); the JPEG from the host's encoder; the
// entrance of the estimate and the priority of the worker from the host's boundaries; the log from the host's function.
#include "a0/m2/experimental/mount_orientation.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "a0/phase0/experimental/live_composite_frame.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/live_view_frame_map.hpp"
#include "a0/phase0/experimental/preview_pair_fresh.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <iomanip>
#include <locale>
#include <sstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

inline constexpr std::chrono::milliseconds kAgentCompositePeriod{80};
// The shortest period that the loop of C takes: a shorter one given by a host is taken as this one, so that the loop never spins.
inline constexpr std::chrono::milliseconds kAgentCompositeMinimumPeriod{20};
// The period of the runtime's worker (the bake of B's table).
inline constexpr std::chrono::milliseconds kAgentBakePeriod{20};

// The newest decoded frames of the two cameras, as the host reads them from its cameras (BGRA, the layout of LiveFramePixels).
struct AgentFramePair {
    LiveFramePixels a, b;
    std::uint64_t number_a{}, number_b{};
    // When each frame arrived (the cameras' own times of their newest frame).
    std::chrono::steady_clock::time_point time_a{}, time_b{};
};
using AgentFrameSource = std::function<std::optional<AgentFramePair>()>;
// Whether each camera holds a frame and when its newest frame came, read without copying a pixel: the worker asks this every pass to know
// whether an estimate that is asked for can begin (the copy of the pixels is made only once it begins).
struct AgentFrameTimes {
    bool present_a{false}, present_b{false};
    std::chrono::steady_clock::time_point time_a{}, time_b{};
};
using AgentFrameTimeSource = std::function<std::optional<AgentFrameTimes>()>;
// Runs the worker of the live registration on its own thread: the host sets the thread's priority around `run`. Empty: as it was started.
using AgentWorkerRun = std::function<void(const std::function<void()>&)>;
// The one place where a picture of C becomes a JPEG. The host gives it; an empty answer or an exception means that no JPEG was made.
using AgentCompositeJpegEncoder = std::function<std::vector<std::uint8_t>(const LiveFramePixels&)>;
using AgentLogFunction = std::function<void(const std::string&)>;

// The sentences of the lane (UTF-8, fixed).
[[nodiscard]] inline std::string AgentCompositeWaitingText() { return "つないだ映像を待っています"; }
[[nodiscard]] inline std::string AgentCompositeRebakingText() { return "位置を変えたつないだ映像を描いています。少しお待ちください"; }
[[nodiscard]] inline std::string AgentCompositeNotBuiltText() {
    return "この位置ではつないだ映像を作れませんでした。直前の映像のまま表示しています";
}
[[nodiscard]] inline std::string AgentCompositeNoJpegText() {
    return "つないだ映像を画像にできませんでした。直前の映像のまま表示しています";
}

// ---- The rows of the band (UTF-8; the client shows them as they are). Provisional wording; the numbers are made here. ----
// The sentence of the first row stands in capture_stage_text.hpp: the result of a capture says it as well.
using capture_stage_text::AgentUnconfirmedRowText;
// Where P came from, and for a position set by hand the amounts entered (LiveHandMovesText, the development preview's words of the amounts).
[[nodiscard]] inline std::string AgentPositionRowText(const LivePlacementView& view) {
    if (view.source == LivePlacementSource::manual && view.hand_entered) {
        return "位置: 手で直した位置（" + LiveHandMovesText(*view.hand_entered) + "。手で直す前の位置から）";
    }
    if (view.source == LivePlacementSource::fixed_condition) return "位置: 校正の時のまま";
    return "位置: " + LivePlacementSourceText(view.source);
}
[[nodiscard]] inline std::string AgentSeamVideoRowText() { return "継ぎ目のずれ（映像）: この画面では測りません"; }
// The seam line of the condition (#385) in millimetres of the output and in its pixels; stage 2 never captures, so the line is not reached.
[[nodiscard]] inline std::string AgentSeamStillRowText(double limit_px, std::uint32_t dpi) {
    if (!std::isfinite(limit_px) || !(limit_px > 0) || dpi == 0) return "継ぎ目の線: まだ撮影していません";
    std::ostringstream mm, px;
    mm.imbue(std::locale::classic());
    px.imbue(std::locale::classic());
    mm << std::fixed << std::setprecision(2) << limit_px * 25.4 / static_cast<double>(dpi);
    px << std::setprecision(4) << limit_px;
    return "継ぎ目の線 約 " + mm.str() + " mm（" + px.str() + " px）: まだ撮影していません";
}
// S of the picture is not the measured one: the nominal S, or (a test's build only) a synthetic one given by the host.
[[nodiscard]] inline std::string AgentViewMapRowText(bool given) {
    return given ? std::string("映像と写真の位置の対応: 試験の値で描いています")
                 : std::string("映像と写真の位置の対応: 名目の値で描いています。開発用の画面と少し違って見える事があります");
}
// The amount of one step of a size, from the same counts as the buttons of the development preview (the client sends no amount).
[[nodiscard]] inline std::string AgentStepSizeText(LiveHandStepSize size) {
    const auto move = LiveHandScreenMoveOf(LiveHandCountsOf(LiveHandButton::right, size));
    const auto turn = LiveHandScreenMoveOf(LiveHandCountsOf(LiveHandButton::turn_clockwise, size));
    return LiveHandStepSizeWord(size) + "（" + live_hand_detail::Fixed(std::abs(move.right_px), 0) + " px・" +
        live_hand_detail::Fixed(std::abs(turn.clockwise_deg), 2) + "°）";
}

enum class AgentCompositeState {
    waiting,      // no picture yet (no frames, or the first plan not baked yet)
    drawn,        // a picture of the plan in force exists
    not_built,    // the last draw failed: the picture drawn before is kept
    unavailable,  // the condition does not draw C at this size (the plan refused it): no picture
};

// The newest picture: the JPEG, its size, its number, the serial of the P it was drawn with, the plan it was drawn with and its pixels.
struct AgentCompositePicture {
    std::uint32_t frame_number{}, placement_serial{}, width{}, height{}, seam_column{};
    std::vector<std::uint8_t> jpeg;
    std::shared_ptr<const FixedPreviewPlan> plan;
    // The columns that both cameras show on each row of the picture (#454), found once for the plan above and shared by every picture drawn
    // with that plan. Null: this picture has none (the search failed or a row broke its rules). Set with the picture, never afterwards.
    std::shared_ptr<const LiveCompositeOverlapRows> overlap;
    LiveFramePixels pixels;
    std::chrono::steady_clock::time_point time_a{}, time_b{};
};

struct AgentCapturePicture {
    std::uint32_t serial{};
    std::shared_ptr<const FixedPreviewPlan> plan;
};

// What a pair capture is given when the condition is read and C is decided not to be drawn at the size of the frames: the size and the overlap
// that the development window gives it in the same case (LivePairPass::capture_width/capture_height and OverlapFor(0)). No plan, no position.
struct AgentUndrawableGeometry {
    unsigned capture_width{}, capture_height{}, overlap{};
};

// What a point on the picture that is shown means (#442): the number, the serial of P and the size of the picture, and the plan that it was
// drawn with. No JPEG and no pixel is copied; the plan is shared, never changed.
struct AgentShownGeometry {
    std::uint32_t frame_number{}, placement_serial{}, width{}, height{};
    std::shared_ptr<const FixedPreviewPlan> plan;
    // The placement of the two cameras that the picture was drawn with (the lane's own).
    a0::m2::experimental::RigPlacement placement{};
};

// The overlap of the picture that is shown (#454): its number, the serial of P and its size, the seam column, and the rows that were found for
// the plan it was drawn with. The rows are shared, never changed; no JPEG and no pixel is copied.
struct AgentShownOverlap {
    std::uint32_t frame_number{}, placement_serial{}, width{}, height{}, seam_column{};
    std::shared_ptr<const LiveCompositeOverlapRows> rows;
};

// What the state of the pipe reads of the lane.
struct AgentCompositeView {
    AgentCompositeState state{AgentCompositeState::waiting};
    bool has_picture{false};
    std::uint32_t frame_number{}, placement_serial{};
    // A position waits to be baked: the picture is the one before it.
    bool rebaking{false};
    // The sentence of the state (empty when a picture of P is out and nothing waits).
    std::string status_text;
    // S of the plan in force, when a plan was chosen; and whether it was given by the host (a test's synthetic S).
    std::optional<LiveViewMaps> view_maps;
    bool view_maps_given{false};
};

class AgentCompositeLane {
public:
    struct Config {
        FixedPreviewSource source;   // the condition (v3) that was read
        a0::m2::experimental::MountOrientation mount{a0::m2::experimental::MountOrientation::normal};
        // The placement of the two cameras that the frames come in: `frames` gives the left frame first (a_ is the camera at the left). The
        // default is the camera A at the left, as the lane always drew.
        a0::m2::experimental::RigPlacement placement{};
        std::shared_ptr<LiveRegistrationRuntime> runtime;
        AgentFrameSource frames;
        AgentCompositeJpegEncoder encoder;
        // S given by the host instead of the build's (a test's synthetic S). Empty: LiveViewMapsFor, as the development preview.
        std::optional<LiveViewMaps> view_maps;
        AgentLogFunction log;
        std::chrono::milliseconds period{kAgentCompositePeriod};
        std::chrono::milliseconds bake_period{kAgentBakePeriod};
        // The entrance of the estimate. Empty: the worker bakes and never estimates.
        LiveEstimatorEntrance live_estimate;
        // Read by the worker only when an entrance is given (see AgentFrameTimes).
        AgentFrameTimeSource frame_times;
        // The host's priority of the worker (see AgentWorkerRun). Empty: as started.
        AgentWorkerRun worker_run;
        // A camera-free test only: finds the overlap rows of a plan in place of LiveCompositeOverlapOf (it may fail, throw or count its
        // calls). The product leaves it empty.
        std::function<std::shared_ptr<const LiveCompositeOverlapRows>(const FixedPreviewPlan&)> overlap_of;
        // The quarter turns of the two placed cameras by side, which the frames are turned by. Empty: both `mount`. The counts in effect are
        // SideTurnsOr(turns, mount).
        std::optional<a0::m2::experimental::SideTurns> turns;
    };

    explicit AgentCompositeLane(Config config) : config_(std::move(config)) {
        if (!config_.runtime) throw std::invalid_argument("composite lane: no runtime");
        config_.period = (std::max)(config_.period, kAgentCompositeMinimumPeriod);
    }
    AgentCompositeLane(const AgentCompositeLane&) = delete;
    AgentCompositeLane& operator=(const AgentCompositeLane&) = delete;
    ~AgentCompositeLane() { Join(); }

    // Starts the loop of C and the runtime's worker. Once. The estimator is made here, before the worker exists, so that what making it throws
    // reaches the host (which then runs no lanes for the session).
    void Start() {
        if (started_) return;
        started_ = true;
        LiveFrameSource frames;
        if (config_.live_estimate) {
            // The estimate is connected the way every host connects it (live_registration_runtime.hpp), and reads the pair that C is drawn from.
            estimator_ = MakeRuntimeLiveEstimator(config_.runtime, config_.live_estimate, LiveRegistrationRangesOfSource(config_.source));
            frames = EstimateFrames();
        } else {
            estimator_ = MakeLiveEstimator([runtime = config_.runtime] { return runtime->CurrentPlan() ? runtime->CurrentPlan() : runtime->BasePlan(); },
                config_.runtime->Design(), LiveEstimatorNotConnected);
            // No frames for an estimate: the worker bakes and never estimates.
            frames = LiveFrameSource{[] { return false; }, {}};
        }
        bake_ = StartWorker(bake_done_, [this, frames = std::move(frames)](std::stop_token stop) {
            const std::function<void()> work = [&] { config_.runtime->Work(stop, {}, frames, estimator_, config_.bake_period); };
            if (config_.worker_run) config_.worker_run(work);
            else work();
        });
        loop_ = StartWorker(loop_done_, [this](std::stop_token stop) {
            std::mutex mutex;
            std::condition_variable_any wake;
            std::unique_lock lock(mutex);
            // A pass that throws is logged once until a pass ends again.
            bool failing = false;
            while (!stop.stop_requested()) {
                try {
                    DrawOnce();
                    failing = false;
                } catch (...) {
                    if (!failing) Log("C agent_composite pass_failure=1");
                    failing = true;
                }
                (void)wake.wait_for(lock, stop, config_.period, [] { return false; });
            }
        });
    }
    // Asks both threads to stop. Does not wait. The picture drawn last stays readable.
    void RequestStop() noexcept {
        loop_.request_stop();
        bake_.request_stop();
    }
    // Stops both threads and waits for them.
    void Join() noexcept {
        RequestStop();
        if (loop_.joinable()) loop_.join();
        if (bake_.joinable()) bake_.join();
    }
    [[nodiscard]] bool Running() const noexcept { return loop_.joinable() && !loop_.get_stop_token().stop_requested(); }
    [[nodiscard]] bool Quiescent() const noexcept { return loop_done_.load() && bake_done_.load(); }

    [[nodiscard]] AgentCompositeView View() const {
        std::lock_guard lock(mutex_);
        return view_;
    }
    // The newest picture (empty: none yet).
    [[nodiscard]] std::optional<AgentCompositePicture> Picture() const {
        std::lock_guard lock(mutex_);
        return picture_;
    }
    // The newest picture while it is shown: not while the frames are not both new (the view says that C waits for them).
    [[nodiscard]] std::optional<AgentCompositePicture> ShownPicture() const {
        std::lock_guard lock(mutex_);
        if (!view_.has_picture) return std::nullopt;
        return picture_;
    }
    // The geometry of the newest picture while it is shown (as ShownPicture), without its JPEG or pixels. Empty: no picture is shown.
    [[nodiscard]] std::optional<AgentShownGeometry> ShownGeometry() const {
        std::lock_guard lock(mutex_);
        if (!view_.has_picture || !picture_) return std::nullopt;
        return AgentShownGeometry{picture_->frame_number, picture_->placement_serial, picture_->width, picture_->height, picture_->plan,
            config_.placement};
    }
    // The overlap of the newest picture while it is shown (as ShownPicture), without its JPEG or pixels. Empty: no picture is shown, or the
    // picture shown has no overlap. It only copies what DrawOnce kept with the picture; it measures nothing.
    [[nodiscard]] std::optional<AgentShownOverlap> ShownOverlap() const {
        std::lock_guard lock(mutex_);
        if (!view_.has_picture || !picture_ || !picture_->overlap) return std::nullopt;
        return AgentShownOverlap{picture_->frame_number, picture_->placement_serial, picture_->width, picture_->height, picture_->seam_column,
            picture_->overlap};
    }
    // The plan that the newest picture was drawn with (the plan "on the screen").
    [[nodiscard]] std::shared_ptr<const FixedPreviewPlan> DrawnPlan() const {
        std::lock_guard lock(mutex_);
        return picture_ ? picture_->plan : nullptr;
    }
    [[nodiscard]] std::optional<AgentCapturePicture> CapturePicture(std::chrono::steady_clock::time_point now) const {
        std::lock_guard lock(mutex_);
        if (!picture_ || !view_.has_picture || view_.state != AgentCompositeState::drawn ||
            !PreviewPairFresh(now, picture_->time_a, picture_->time_b)) return std::nullopt;
        return AgentCapturePicture{picture_->placement_serial, picture_->plan};
    }
    // The size and overlap that a pair capture is given while the condition is read and C is decided not to be drawn at the size of the
    // frames (the development window's case "no picture by condition"). Empty in every other state: C drawn, not yet decided, stale frames.
    [[nodiscard]] std::optional<AgentUndrawableGeometry> UndrawableGeometry() const {
        std::lock_guard lock(mutex_);
        if (view_.state != AgentCompositeState::unavailable) return std::nullopt;
        return undrawable_;
    }
    [[nodiscard]] const std::shared_ptr<LiveRegistrationRuntime>& Runtime() const noexcept { return config_.runtime; }
    // The period that the loop of C waits between passes (never below kAgentCompositeMinimumPeriod).
    [[nodiscard]] std::chrono::milliseconds Period() const noexcept { return config_.period; }

    // One pass of the loop of C. Public so that the loop is the only thread that draws but a host can see what one pass does.
    void DrawOnce() {
        if (!config_.frames) return;
        std::optional<AgentFramePair> pair;
        try {
            pair = config_.frames();
        } catch (...) {
            pair.reset();
        }
        if (!pair) return;
        // As in the development preview: C is drawn only from a pair whose two frames are both new (PreviewPairFresh), and is not shown
        // otherwise. A camera that stopped sending stops C.
        if (!PreviewPairFresh(std::chrono::steady_clock::now(), pair->time_a, pair->time_b)) {
            std::lock_guard lock(mutex_);
            if (view_.state != AgentCompositeState::unavailable) view_.state = AgentCompositeState::waiting;
            // The frames are stale: the decision of an earlier pair is not offered for a capture until a fresh pair is decided again.
            undrawable_.reset();
            view_.has_picture = false;
            view_.rebaking = false;
            view_.status_text = AgentCompositeWaitingText();
            return;
        }
        // Each frame is turned by its side's count; the plan is chosen for the stored order of the reduced frames (the same for both).
        const auto turns = a0::m2::experimental::SideTurnsOr(config_.turns, config_.mount);
        // The pass is the development window's own function (TakeLivePairPass), so that the choice and the size and overlap a pair capture is
        // given when C cannot be drawn are made in one place. The lane holds its frames in slot order; the pass takes them in registered order.
        const LiveViewMaps* maps = config_.view_maps ? &*config_.view_maps : nullptr;
        const auto registered = a0::m2::experimental::ToSides(config_.placement, std::array<const LiveFramePixels*, 2>{&pair->a, &pair->b});
        const auto pass = TakeLivePairPass(choice_, config_.source, LiveCompositeArrangement{config_.placement, turns}, *registered[0], *registered[1], maps);
        const auto& reduced = pass.reduced;
        if (pass.chosen_now) {
            const auto& chosen = *choice_.choice;
            if (chosen.mode == PreviewCMode::fixed_composite && chosen.plan.live) config_.runtime->PublishBase(chosen.plan);
            else config_.runtime->ClearBase();
            std::string line = "C agent_composite_plan width=" + std::to_string(reduced.view_width) + " height=" + std::to_string(reduced.view_height) +
                " mode=" + (chosen.mode == PreviewCMode::fixed_composite ? "fixed-composite" : "unavailable");
            if (chosen.mode == PreviewCMode::fixed_composite) {
                line += " " + LiveViewMapLogFields(chosen.plan.view_maps);
                if (config_.view_maps) line += " live_view_map_given=1";
            }
            line += " quality_accepted=0";
            Log(line);
            std::lock_guard lock(mutex_);
            if (chosen.mode == PreviewCMode::fixed_composite) view_.view_maps = chosen.plan.view_maps;
            else view_.view_maps.reset();
            view_.view_maps_given = config_.view_maps.has_value();
        }
        const auto& chosen = *choice_.choice;
        if (chosen.mode != PreviewCMode::fixed_composite) {
            const auto frame = DrawLiveComposite(chosen, reduced.a, reduced.b);
            std::lock_guard lock(mutex_);
            picture_.reset();
            view_.state = AgentCompositeState::unavailable;
            view_.has_picture = false;
            view_.frame_number = 0;
            view_.placement_serial = 0;
            view_.rebaking = false;
            view_.status_text = frame.text.empty() ? AgentCompositeNotBuiltText() : frame.text;
            // The condition is read and C is decided not to be drawn at this size: a pair capture is given the size and overlap the
            // development window gives it in the same case (the pass above), with no position.
            if (chosen.mode == PreviewCMode::unavailable) undrawable_ = AgentUndrawableGeometry{pass.capture_width, pass.capture_height, pass.OverlapFor(0)};
            else undrawable_.reset();
            return;
        }
        {
            std::lock_guard lock(mutex_);
            undrawable_.reset();
        }
        // C is drawn only with a table baked for P: the plan in force (or the base plan before the first bake), and only when it is drawn with P
        // and P did not change while it was looked at.
        const auto& runtime = config_.runtime;
        const auto serial_before = runtime->Status().placement.serial;
        auto plan = runtime->CurrentPlan();
        if (!plan) plan = runtime->BasePlan();
        const bool drawable = plan && runtime->DrawnWithPlacement(plan);
        const auto serial_after = runtime->Status().placement.serial;
        if (!drawable || serial_before != serial_after) {
            std::lock_guard lock(mutex_);
            view_.rebaking = true;
            view_.status_text = picture_ ? AgentCompositeRebakingText() : AgentCompositeWaitingText();
            return;
        }
        {
            // As in the development preview: a pair that was drawn already is not drawn again (the same frame numbers), unless the plan of P
            // changed since.
            std::lock_guard lock(mutex_);
            if (picture_ && view_.has_picture && picture_->plan == plan && pair->number_a == drawn_number_a_ && pair->number_b == drawn_number_b_)
                return;
        }
        FixedPreviewChoice draw;
        draw.mode = chosen.mode;
        draw.plan = *plan;
        const auto frame = DrawLiveComposite(draw, reduced.a, reduced.b);
        if (frame.outcome != LiveCompositeOutcome::drawn) {
            Fail(AgentCompositeNotBuiltText(), "draw");
            return;
        }
        std::vector<std::uint8_t> jpeg;
        try {
            if (config_.encoder) jpeg = config_.encoder(frame.pixels);
        } catch (...) {
            jpeg.clear();
        }
        if (jpeg.empty()) {
            Fail(AgentCompositeNoJpegText(), "jpeg");
            return;
        }
        // The overlap of the plan, found here when this plan differs from the one of the last picture: outside every lock, and never a reason
        // not to keep the picture (a failure is "none for this picture").
        const auto overlap = OverlapFor(plan);
        std::lock_guard lock(mutex_);
        last_failure_.clear();
        AgentCompositePicture next;
        if (frame_counter_ < 2'147'483'647U) ++frame_counter_;
        next.frame_number = frame_counter_;
        next.placement_serial = static_cast<std::uint32_t>((std::min<std::uint64_t>)(serial_before, 2'147'483'647ULL));
        next.width = frame.pixels.width;
        next.height = frame.pixels.height;
        next.seam_column = frame.seam_column;
        next.jpeg = std::move(jpeg);
        next.plan = plan;
        next.overlap = overlap;
        next.pixels = frame.pixels;
        next.time_a = pair->time_a;
        next.time_b = pair->time_b;
        picture_ = std::move(next);
        drawn_number_a_ = pair->number_a;
        drawn_number_b_ = pair->number_b;
        view_.state = AgentCompositeState::drawn;
        view_.has_picture = true;
        view_.frame_number = picture_->frame_number;
        view_.placement_serial = picture_->placement_serial;
        view_.rebaking = false;
        view_.status_text.clear();
    }

private:
    struct MarkThreadDone {
        std::atomic<bool>& flag;
        ~MarkThreadDone() { flag.store(true); }
    };
    template<class Work>
    static std::jthread StartWorker(std::atomic<bool>& finished, Work work) {
        finished.store(false);
        try {
            return std::jthread([&finished, work=std::move(work)](std::stop_token stop) {
                const MarkThreadDone done{finished};
                work(stop);
            });
        } catch (...) {
            finished.store(true);
            throw;
        }
    }

    void Log(const std::string& line) const {
        try {
            if (config_.log) config_.log(line);
        } catch (...) {
        }
    }
    // The frames of the estimate (the worker's thread): ready reads the times only; the snapshot copies the newest pair once a job begins and
    // reduces and turns it as C's pair is (live_composite_frame.hpp, the functions the development preview calls).
    LiveFrameSource EstimateFrames() const {
        LiveFrameSource frames;
        frames.ready = [this] {
            if (!config_.frame_times) return false;
            std::optional<AgentFrameTimes> times;
            try {
                times = config_.frame_times();
            } catch (...) {
                return false;
            }
            return times.has_value() &&
                LiveEstimatePairReady(times->present_a, times->present_b, times->time_a, times->time_b, std::chrono::steady_clock::now());
        };
        frames.snapshot = [this](a0::m2::render::BgrImage& a, a0::m2::render::BgrImage& b) {
            if (!config_.frames) return false;
            const auto pair = config_.frames();
            if (!(pair.has_value() &&
                SnapshotReducedLivePair(pair->a, pair->b, pair->time_a, pair->time_b, std::chrono::steady_clock::now(), config_.mount, a, b)))
                return false;
            // The snapshot turned both frames by `mount`; each side takes what its own count adds to that, so that the estimate reads the
            // pair that C is drawn from (ReduceLivePair with the counts in effect). Nothing is added for a placement that `mount` says.
            const auto turns = a0::m2::experimental::SideTurnsOr(config_.turns, config_.mount);
            const auto of_mount = a0::m2::experimental::QuarterTurnsOf(config_.mount);
            a0::m2::experimental::TurnImageInPlace(a, turns.left - of_mount);
            a0::m2::experimental::TurnImageInPlace(b, turns.right - of_mount);
            return true;
        };
        return frames;
    }
    // The overlap rows of the plan that a picture is drawn with (the loop's thread only). They are found when the plan is not the one that
    // the rows were last found for, once, and kept while the plan stays. A search that fails (LiveCompositeOverlapOf gives nothing) is kept
    // as "none for this plan" and is not tried again for it; one fixed line without a number says so, once for each plan.
    std::shared_ptr<const LiveCompositeOverlapRows> OverlapFor(const std::shared_ptr<const FixedPreviewPlan>& plan) {
        if (overlap_plan_ == plan) return overlap_rows_;
        std::shared_ptr<const LiveCompositeOverlapRows> rows;
        try {
            if (plan) rows = config_.overlap_of ? config_.overlap_of(*plan) : LiveCompositeOverlapOf(*plan);
        } catch (...) {
            rows.reset();
        }
        overlap_plan_ = plan;
        overlap_rows_ = rows;
        if (!rows) Log("C agent_composite_overlap_not_built");
        return rows;
    }
    // The picture of P could not be made: the one before stays (not built), or, with none, the lane still waits.
    void Fail(const std::string& text, const char* code) {
        bool first = false;
        {
            std::lock_guard lock(mutex_);
            first = last_failure_ != code;
            last_failure_ = code;
            view_.rebaking = false;
            view_.status_text = text;
            view_.state = picture_ ? AgentCompositeState::not_built : AgentCompositeState::waiting;
        }
        if (first) Log(std::string("C agent_composite_not_built reason=") + code + " quality_accepted=0");
    }

    Config config_;
    LiveCompositeChoice choice_;   // the loop's thread only
    std::shared_ptr<const FixedPreviewPlan> overlap_plan_;                // the plan that overlap_rows_ was found for (the loop's thread only)
    std::shared_ptr<const LiveCompositeOverlapRows> overlap_rows_;        // null: none for overlap_plan_ (the loop's thread only)
    LiveEstimator estimator_;
    bool started_{false};
    std::uint32_t frame_counter_{0};
    std::string last_failure_;
    mutable std::mutex mutex_;
    std::optional<AgentCompositePicture> picture_;
    std::optional<AgentUndrawableGeometry> undrawable_;   // set with state unavailable by a decided condition (under mutex_)
    std::uint64_t drawn_number_a_{}, drawn_number_b_{};   // the frame numbers of the pair that picture_ was drawn from
    AgentCompositeView view_;
    std::atomic<bool> loop_done_{true}, bake_done_{true};
    std::jthread loop_, bake_;   // last: stopped and joined first
};

} // namespace a0::phase0::experimental
