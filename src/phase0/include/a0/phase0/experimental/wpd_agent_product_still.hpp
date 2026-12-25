#pragma once

#include "a0/phase0/experimental/agent_stage2_composite.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/live_capture_handoff.hpp"
#include "a0/phase0/experimental/live_hand_lane.hpp"
#include "a0/phase0/experimental/live_registration_runtime.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still_host.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"
#include "a0/phase0/hardware_process_lease.hpp"
#include "a0/phase0/sha256_hex.hpp"

#include <PortableDevice.h>
#include <WpdMtpExtensions.h>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace a0::phase0::experimental {

// WpdAgentProductStillHost: wpd_agent_product_still_host.hpp.

namespace wpd_agent_product_still_detail {

inline void Check(HRESULT status) {
    if (status != S_OK) throw std::runtime_error("camera session operation failed");
}

inline WpdValues NativeClient() {
    WpdValues client;
    Check(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client)));
    Check(client->SetStringValue(WPD_CLIENT_NAME, L"A0 WPD Pair Capture"));
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 0));
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 1));
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0));
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_DESIRED_ACCESS, GENERIC_READ | GENERIC_WRITE));
    Check(client->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION));
    return client;
}

// The open sessions that a capture borrows from the Live workers (#426, ADR-0044), one place for each registered body. The job of a
// capture holds the only slot of that capture. The host fills it while the workers are parked (Put for each body, then Activate), the
// ports of the capture send through the borrowed devices (Borrow), and ReturnAll gives every session back to its worker. A session
// is lent by the camera's hand-over word; the slot holds the two calls that ask the word and return to it with the token of this lend,
// so that nothing here names the camera.
class ProductStillLoan final {
public:
    struct Borrowed {
        Microsoft::WRL::ComPtr<IPortableDevice> device;
        std::string identity;
    };
    ProductStillLoan() = default;
    ~ProductStillLoan() { (void)ReturnAll(); }
    ProductStillLoan(const ProductStillLoan&) = delete;
    ProductStillLoan& operator=(const ProductStillLoan&) = delete;

    // Host thread, from the visit of the lend. `lent_now` says whether the session is lent to this capture now, and `give_back`
    // returns it; `identity` is the identity the Live worker read when it opened the session. False: nothing was kept, and the caller
    // returns the session itself.
    [[nodiscard]] bool Put(std::size_t index, Microsoft::WRL::ComPtr<IPortableDevice> device, std::function<bool()> lent_now,
        std::function<void()> give_back, std::string identity) noexcept {
        try {
            std::lock_guard lock(mutex_);
            if (active_ || index >= bodies_.size() || bodies_[index].give_back || !device || !lent_now || !give_back || identity.empty())
                return false;
            auto& body = bodies_[index];
            body.device = std::move(device);
            body.lent_now = std::move(lent_now);
            body.give_back = std::move(give_back);
            body.identity = std::move(identity);
            return true;
        } catch (...) {
            return false;
        }
    }
    [[nodiscard]] bool Holds(std::size_t index) const noexcept {
        try {
            std::lock_guard lock(mutex_);
            return index < bodies_.size() && static_cast<bool>(bodies_[index].give_back);
        } catch (...) {
            return false;
        }
    }
    // From here the capture sends through the lent sessions and opens none.
    void Activate() {
        std::lock_guard lock(mutex_);
        active_ = true;
    }
    [[nodiscard]] bool Active() const {
        std::lock_guard lock(mutex_);
        return active_;
    }
    // True only while the session of the body is lent to this capture.
    [[nodiscard]] bool LentNow(std::size_t index) const noexcept {
        try {
            std::lock_guard lock(mutex_);
            return active_ && index < bodies_.size() && bodies_[index].lent_now && bodies_[index].lent_now();
        } catch (...) {
            return false;
        }
    }
    // The device and the identity of a body whose session is lent to this capture now; empty for any other body.
    [[nodiscard]] std::optional<Borrowed> Borrow(std::size_t index) const {
        std::lock_guard lock(mutex_);
        if (!active_ || index >= bodies_.size()) return std::nullopt;
        const auto& body = bodies_[index];
        if (!body.device || !body.lent_now || !body.lent_now()) return std::nullopt;
        return Borrowed{body.device, body.identity};
    }
    // Gives every session back to its worker: for each body the reference to its device is dropped first, then the session is
    // returned with the token of its lend, and the two calls are dropped. After the first call the slot holds nothing of a camera, so
    // a second call does nothing. True when a session was given back by this call.
    bool ReturnAll() noexcept {
        bool returned = false;
        try {
            std::lock_guard lock(mutex_);
            active_ = false;
            for (auto& body : bodies_) {
                body.device.Reset();
                if (body.give_back) {
                    try {
                        body.give_back();
                        returned = true;
                    } catch (...) {}
                }
                body.give_back = nullptr;
                body.lent_now = nullptr;
                body.identity.clear();
            }
        } catch (...) {}
        return returned;
    }

private:
    struct Body {
        Microsoft::WRL::ComPtr<IPortableDevice> device;
        std::function<bool()> lent_now;
        std::function<void()> give_back;
        std::string identity;
    };
    mutable std::mutex mutex_;
    std::array<Body, 2> bodies_;
    bool active_{};
};

class NativeStillPort final {
public:
    NativeStillPort(WpdAgentStillCaptureControl& control, WpdAgentStillClock::time_point deadline,
        WpdAgentProductStillHost host)
        : control_(control), deadline_(deadline), host_(std::move(host)) {}
    ~NativeStillPort() { (void)Close(); }
    NativeStillPort(const NativeStillPort&) = delete;
    NativeStillPort& operator=(const NativeStillPort&) = delete;

    void Open(const std::wstring& id, std::string_view expected_identity) {
        if (!CanSend() || control_.stop_requested.load() || id.empty() || expected_identity.empty() || !host_.read_identity)
            throw std::runtime_error("camera binding or capture admission unavailable");
        Check(CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&device_)));
        auto client = NativeClient();
        watchdog_ = std::jthread([this](std::stop_token stop) { Watch(stop); });
        {
            Busy call(*this, false);
            if (!CanSend() || control_.stop_requested.load()) throw std::runtime_error("camera opening was cancelled");
            open_attempted_ = true;
            Check(device_->Open(id.c_str(), client.Get()));
            opened_ = true;
        }
        Busy identity(*this, false);
        if (!CanSend() || control_.stop_requested.load() ||
            host_.read_identity(device_.Get()) != expected_identity || !CanSend() || control_.stop_requested.load())
            throw std::runtime_error("camera identity was not confirmed");
    }

    // #426: sends through a session that a Live worker opened and lent to this capture, in place of Open. Nothing is created, no
    // device is opened and no identity is read here: the identity is the one the worker read when it opened the session, and it has to
    // be the one registered for the body. Refused unless the session is lent to this capture now. The watchdog of the port starts.
    void Adopt(std::shared_ptr<ProductStillLoan> loan, std::size_t index, std::string_view expected_identity,
        std::atomic<bool>* live_fault) {
        if (!CanSend() || control_.stop_requested.load() || !loan || expected_identity.empty())
            throw std::runtime_error("camera binding or capture admission unavailable");
        auto borrowed = loan->Borrow(index);
        if (!borrowed || !borrowed->device) throw std::runtime_error("camera session was not lent to this capture");
        if (borrowed->identity.empty() || borrowed->identity != expected_identity)
            throw std::runtime_error("camera binding changed");
        adopted_ = true;
        loan_ = std::move(loan);
        loan_index_ = index;
        live_fault_ = live_fault;
        device_ = std::move(borrowed->device);
        watchdog_ = std::jthread([this](std::stop_token stop) { Watch(stop); });
    }

    // An adopted port owns its session only while the session is lent to its capture.
    [[nodiscard]] bool Owns() const noexcept {
        if (adopted_) return !closed_ && loan_ && loan_->LentNow(loan_index_);
        return opened_ && !closed_;
    }

    [[nodiscard]] bool CanSend() const noexcept {
        try {
            return !cancelled_.load() && !control_.ending.load() && WpdAgentStillClock::now() < deadline_ &&
                WpdAgentStillClock::now() < host_.expires && host_.parent_alive && host_.parent_alive();
        } catch (...) {
            return false;
        }
    }

    WpdLiveViewExchange Exchange(IPortableDeviceValues* request) {
        GUID category{};
        DWORD command{};
        const bool has_key = request && ProductLiveGuid(request, WPD_PROPERTY_COMMON_COMMAND_CATEGORY, category) &&
            ProductLiveUnsigned32(request, WPD_PROPERTY_COMMON_COMMAND_ID, command);
        const PROPERTYKEY key{category, command};
        const bool end = has_key && IsEqualPropertyKey(key, WPD_COMMAND_MTP_EXT_END_DATA_TRANSFER);
        if (!Owns() || (!end && !CanSend())) throw std::runtime_error("camera session ownership or admission ended");
        Busy call(*this, end);
        if (!Owns() || (!end && !CanSend())) throw std::runtime_error("camera session ownership or admission ended");
        WpdLiveViewExchange reply;
        // The capture channel admits the exact command and context before calling the port.
        reply.status = device_->SendCommand(0, request, &reply.results);
        return reply;
    }

    bool Close() noexcept {
        if (closed_) return close_confirmed_;
        closed_ = true;
        if (adopted_) {
            // A borrowed session is not closed by its borrower: the port ends its watchdog and drops its reference to the device.
            // The Live worker stops and closes the session after it was given back, so nothing is left unconfirmed here.
            watchdog_.request_stop();
            if (watchdog_.joinable()) watchdog_.join();
            device_.Reset();
            close_confirmed_ = true;
            return true;
        }
        if (open_attempted_) {
            try {
                Busy call(*this, true);
                close_confirmed_ = device_->Close() == S_OK;
            } catch (...) {}
            if (!close_confirmed_) control_.close_unconfirmed.store(true);
        } else {
            close_confirmed_ = true;
        }
        watchdog_.request_stop();
        if (watchdog_.joinable()) watchdog_.join();
        return close_confirmed_;
    }

private:
    struct Busy {
        NativeStillPort& owner;
        Busy(NativeStillPort& port, bool cleanup) : owner(port) {
            std::unique_lock lock(owner.mutex_);
            owner.cancel_finished_.wait(lock, [&] { return !owner.cancel_in_progress_; });
            owner.started_ = WpdAgentStillClock::now();
            owner.cleanup_ = cleanup;
            owner.cancelled_current_ = false;
        }
        ~Busy() {
            std::lock_guard lock(owner.mutex_);
            owner.started_.reset();
        }
    };

    void Watch(std::stop_token stop) noexcept {
        const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(com)) {
            cancelled_.store(true);
            return;
        }
        while (!stop.stop_requested()) {
            Microsoft::WRL::ComPtr<IPortableDevice> device;
            {
                std::lock_guard lock(mutex_);
                if (started_ && !cancelled_current_) {
                    const auto now = WpdAgentStillClock::now();
                    // A call on a borrowed session is cancelled only when it stalls: the ending, the deadline and the end of the
                    // lease refuse new sends (CanSend) and let the call in flight finish, so that the session goes back whole.
                    if (now - *started_ >= std::chrono::seconds{12} ||
                        (!adopted_ && !cleanup_ && (control_.ending.load() || now >= deadline_ || now >= host_.expires))) {
                        cancelled_current_ = true;
                        cancel_in_progress_ = true;
                        cancelled_.store(true);
                        if (adopted_ && live_fault_) live_fault_->store(true);
                        device = device_;
                    }
                }
            }
            if (device) {
                (void)device->Cancel();
                {
                    std::lock_guard lock(mutex_);
                    cancel_in_progress_ = false;
                }
                cancel_finished_.notify_all();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{50});
        }
        CoUninitialize();
    }

    WpdAgentStillCaptureControl& control_;
    WpdAgentStillClock::time_point deadline_;
    WpdAgentProductStillHost host_;
    Microsoft::WRL::ComPtr<IPortableDevice> device_;
    std::mutex mutex_;
    std::condition_variable cancel_finished_;
    std::optional<WpdAgentStillClock::time_point> started_;
    bool cleanup_{}, cancelled_current_{}, cancel_in_progress_{};
    std::atomic<bool> cancelled_{false};
    bool open_attempted_{}, opened_{}, closed_{}, close_confirmed_{};
    // #426: set by Adopt before the watchdog starts and not changed afterwards.
    bool adopted_{};
    std::shared_ptr<ProductStillLoan> loan_;
    std::size_t loan_index_{};
    std::atomic<bool>* live_fault_{};
    std::jthread watchdog_;
};

// Whether the stage 2 session can lend the open sessions of its cameras to a capture (#426): only a session whose cameras carry the
// hand-over word says so. A session without the member (a test's) and the session of the standard cameras say no.
template<class Stage2Session>
inline constexpr bool kStageLendsLiveSessions = requires { requires Stage2Session::kStillLoan; };

// #426: whether the answer to a command that went through a borrowed session says that the session itself failed: the command was not
// dispatched, it came back with no results or with no status of its own, or the driver says that it failed. An answer of the body,
// a refusal by its response code included, is not a fault of the session. A fault makes every later capture of the process stop and
// close Live View first (the stage 3 session reads the mark when the loan ends); it never refuses a capture.
[[nodiscard]] inline bool BorrowedSessionFaulted(const WpdLiveViewExchange& reply) {
    switch (InspectWpdLiveViewCommand(reply.status, reply.results.Get(), false).error) {
    case WpdLiveViewResultError::DispatchFailed:
    case WpdLiveViewResultError::MissingResults:
    case WpdLiveViewResultError::MissingCommandStatus:
    case WpdLiveViewResultError::CommandFailed:
        return true;
    default:
        return false;
    }
}

// The lend of the product (the job's take_loan), for a stage 2 session that can lend. Each session is kept in the slot only when the
// identity its worker read at the open is the one registered for the body; every body of `lendable` (the bodies the frozen view found)
// has to be kept, or everything goes back and the answer is false. On true the slot is active. Never throws.
template<class Stage2Session, class Identities, class Present>
[[nodiscard]] inline bool TakeProductStillLoan(Stage2Session& stage, ProductStillLoan& slot, const Identities& registered,
    const Present& lendable) noexcept {
    bool lent = false;
    try {
        lent = stage.TakeStillLoan([&](std::size_t index, auto& camera, auto token) {
            if (index >= registered.size() || registered[index].empty() || camera.OpenedIdentity() != registered[index]) return false;
            auto* word = &camera.Loan();
            return slot.Put(index, camera.LoanDevice(), [word, token] { return word->IsLentTo(token); },
                [word, token] { (void)word->Return(token); }, registered[index]);
        });
        for (std::size_t index = 0; lent && index < lendable.size(); ++index) {
            if (lendable[index] && !slot.Holds(index)) lent = false;
        }
        if (lent) slot.Activate();
    } catch (...) {
        lent = false;
    }
    if (!lent) (void)slot.ReturnAll();
    return lent;
}

// What the stage 3 session's wait on the stage 2 session answers (the boundary capture_closed).
// #426: while a hold is open the wait is the wait for the parked workers. Held says that the sessions may be lent. A hold that is over
// without a loan has begun the close of today, which is polled below; Live that ends by itself is waited for and said as LiveEnded,
// with nothing closed by the capture.
template<class Stage2Session>
[[nodiscard]] inline WpdAgentCaptureCloseProgress ProductCaptureClosed(Stage2Session& stage) {
    using Progress = typename Stage2Session::StillCloseProgress;
    if constexpr (kStageLendsLiveSessions<Stage2Session>) {
        if (stage.StillHoldActive()) {
            using Hold = typename Stage2Session::StillHoldProgress;
            const auto hold = stage.PollStillHold();
            if (hold == Hold::waiting) return WpdAgentCaptureCloseProgress::Waiting;
            if (hold == Hold::held) return WpdAgentCaptureCloseProgress::Held;
        }
        if (stage.StillLiveEnding()) {
            using LiveEnd = typename Stage2Session::LiveEndProgress;
            return stage.PollLiveEnd() == LiveEnd::waiting ? WpdAgentCaptureCloseProgress::Waiting
                                                           : WpdAgentCaptureCloseProgress::LiveEnded;
        }
    }
    switch (stage.PollStillClose()) {
    case Progress::waiting: return WpdAgentCaptureCloseProgress::Waiting;
    case Progress::closed: return WpdAgentCaptureCloseProgress::Closed;
    default: return WpdAgentCaptureCloseProgress::Failed;
    }
}

// What the capture is given: the same conversion as the development preview's window (live_capture_handoff.hpp).
inline a0::m2::experimental::ConfirmedPosition Confirmed(const LivePlacementGrant& grant) {
    return ConfirmedPositionOfGrant(grant);
}

// The placement of the two cameras (#463), given to the stage 2 session's boundaries: the reader of its record (the folder of the records as
// the store reads it), the writer (the one exclusive publish of a record, which never replaces and never skips a number) and the maker of the
// condition of a placement that is not the condition's own. They come from the boundary of the calibration (`parts`), which holds the one
// settings root that its product boundaries make at the start; no root is made here. The standard Agent's boundary has none: the session then
// has no record (today's placement from the condition, a change that is not kept) and draws no other placement. The session calls the writer
// only from its change of the placement, which only a press of a person makes (the start and a refused press write nothing).
template <class Stage2Boundaries>
void InstallAgentRigLayout(Stage2Boundaries& boundaries, const AgentRigLayoutParts& parts) {
    boundaries.rig_layout_reader = parts.reader;
    boundaries.rig_layout_writer = parts.writer;
    boundaries.provisional_condition = parts.provisional;
}

// `no_picture` is the geometry of a view frozen while the condition is read and C is decided not to be drawn at the size of the frames (the
// development window's case "no picture by condition"): the view has no drawn plan and no grant, and the setup carries the condition and the
// geometry that the window gives it (the stored size of the reduced frames, the overlap it gives with none held, no vertical shift, no
// position), so the capture composes at the geometry level that needs none. A condition that is read with neither a view nor this still throws.
inline WpdAgentStillCaptureSetup CaptureSetupFromFrozenView(const AgentCondition& condition,
    const FixedPreviewPlan* drawn, const std::optional<LivePlacementGrant>& grant,
    const std::optional<AgentUndrawableGeometry>& no_picture = std::nullopt) {
    namespace review = a0::m2::experimental;
    WpdAgentStillCaptureSetup setup;
    // The orientation of a report v13 (A left, both turned alike by 0 or 2): UniformMountOrientation is the only place that says it. Any other
    // placement is reported as v14, whose counts by side are in composite_placement (ReviewTurnsOfBody turns each original by its own count);
    // there the value here is normal and turns nothing.
    const auto mount = review::UniformMountOrientation(condition.rig.placement).value_or(review::MountOrientation::normal);
    setup.geometry.orientation = mount;
    // The placement of the frozen view: the one the picture on the screen was drawn with when the button was pressed (the view carries its own
    // copy of the condition), so a swap made afterwards changes nothing of this capture. It is set even when no composite can be made, so the
    // words of the result name the cameras by the place they stood in.
    review::CompositePlacement composite;
    composite.placement = condition.rig.placement;
    composite.provisional = condition.rig.provisional;
    if (condition.rig.provisional) composite.parent_condition_sha256 = condition.sha256;
    composite.layout_record_unreadable = condition.rig.RecordUnreadable();
    setup.composite_placement = std::move(composite);
    setup.placement_uncovered = condition.code == AgentConditionCode::layout_uncovered;
    if (setup.placement_uncovered) setup.uncovered_condition_sha256 = condition.sha256;
    if (!condition.Read()) return setup;
    if (!drawn && !grant && no_picture) {
        setup.geometry = {no_picture->capture_width, no_picture->capture_height, no_picture->overlap, 0, 0, mount};
        (void)review::ScalePreviewReviewGeometry(setup.geometry, a0::m2::kD810SensorWidthPixels, a0::m2::kD810SensorHeightPixels);
        setup.selection.loaded = *condition.source.loaded_v3;
        return setup;
    }
    if (!drawn || !grant) throw std::runtime_error("registered capture has no frozen view");

    // The report keeps the reduced source size and the nominal alignment fields
    // used by the development preview. The registered profile determines the render. The size is the one of the reduced frames in their
    // stored order (the same for the two cameras, whatever their counts), as the plan drawn was made with.
    setup.geometry = {drawn->view_width, drawn->view_height, drawn->view_width * 30U / 100U,
        0, grant->serial, mount};
    (void)review::ScalePreviewReviewGeometry(setup.geometry, a0::m2::kD810SensorWidthPixels, a0::m2::kD810SensorHeightPixels);
    setup.selection.loaded = *condition.source.loaded_v3;
    setup.position = Confirmed(*grant);
    // #445: the hand base of a position set by hand, for the hand adjustment of the result (empty for every other position).
    setup.hand_base = grant->hand_base;
    return setup;
}

// The verified report's record goes to the live view of the session the capture froze, as in the development preview's window
// (live_capture_handoff.hpp). A record at the level photo-corrected is taken as the position machine says (never over a position set by
// hand) and waits to be drawn in the session that starts after the capture; a record that the machine refuses changes nothing. The
// capture is over either way, and nothing here throws for a level, so the live view starts again after the capture.
inline void ApplyVerifiedReview(LiveRegistrationRuntime& runtime,
    const a0::m2::experimental::SavedFixedCompositeRegistration& record) {
    (void)ApplyCaptureRecordToLive(&runtime, record);
}

// The end of a capture's job, run by the host before Live View can start again: the stage 2 session closes its still, and the frozen runtime
// (when the freeze gave one) takes the verified review of a pair capture (ShouldApplyVerifiedReview) or ends its capture for every other
// purpose, so a calibration shot and a one-camera capture never give the live view a position corrected from their photos.
template<class Stage2Session, class RuntimePtr, class Review>
inline void FinishProductCapture(Stage2Session& stage, const RuntimePtr& frozen_runtime, const std::optional<Review>& verified_review,
    WpdAgentCapturePurpose purpose) {
    stage.EndStillClose();
    if (!frozen_runtime) return;
    try {
        if (ShouldApplyVerifiedReview(purpose) && verified_review) ApplyVerifiedReview(*frozen_runtime, *verified_review);
        else frozen_runtime->EndCapture();
    } catch (...) {
        frozen_runtime->EndCapture();
        throw;
    }
}

// The row that says how many presses of the hand that were waiting when the capture froze were dropped (the capture is taken without them).
// Added to the result of a capture when the room of the rows allows it; a failure to make the row changes nothing of the result. A capture
// of one camera says it in the sentence that the development window shows for one camera (LiveCaptureUnenteredResultText with `pair`
// false): it makes no composite, so there is no JPEG or live position to speak of.
inline void AddUnenteredPressRow(WpdAgentStillCaptureCompletion& completion, unsigned unentered, bool pair = true) {
    if (unentered == 0 || completion.result.rows.size() >= kWpdAgentV3MaxRows) return;
    try {
        completion.result.rows.push_back({"handNotice",
            pair ? LiveCaptureUnenteredAskText(unentered) : LiveCaptureUnenteredResultText(unentered, false)});
    }
    catch (...) {}
}

// The row that says the estimate just before the shot decided no position, with the reason (#467). It is the sentence of the live screens
// (LiveEstimateNotDecidedBeforeCaptureText), so that the result says what the state row said. Its kind is handNotice, which a version remade
// from the saved photos carries over from the version shown. Added only for a pair capture, when the room of the rows allows it; a failure to
// make the row changes nothing of the result.
inline void AddEstimateNotDecidedRow(WpdAgentStillCaptureCompletion& completion, bool not_decided, const std::vector<std::string>& reasons) {
    if (!not_decided || completion.result.rows.size() >= kWpdAgentV3MaxRows) return;
    try {
        auto text = wpd_agent_still_capture_detail::FitPipeTextOrEmpty(LiveEstimateNotDecidedBeforeCaptureText(reasons));
        if (!text.empty()) completion.result.rows.push_back({"handNotice", std::move(text)});
    }
    catch (...) {}
}

// The three boundaries of the tilt against the mat (display only; the session never lets the value decide anything). The measuring reads the
// verified original again as it is stored, checked against the size and the SHA-256 the capture recorded, and measures it with the profile of
// its camera by the component the development preview uses; a file that cannot be read or does not match its record throws, and the board says
// the picture could not be read. It runs at the lowest priority of the thread it gets. The log is the host's.
template<class Stage2Session>
inline void AddMatTiltBoundaries(WpdAgentStage3Boundaries<Stage2Session>& boundaries, std::function<void(std::string_view)> log) {
    boundaries.measure_mat_tilt = [](const MatTiltSource& source) {
        const auto picture = a0::m2::experimental::LoadVerifiedOriginalAsStored(source.original, source.bytes, source.sha256,
            [](const std::vector<std::uint8_t>& bytes) { return a0::phase0::Sha256Hex(bytes); });
        return a0::m2::experimental::grid_sheet_tilt_display::MeasureMatTilt(source.camera,
            a0::m2::experimental::grid_sheet_tilt::ViewOf(picture), source.profile);
    };
    boundaries.mat_tilt_low_priority = [](const std::function<void()>& run) {
        const ScopedThreadPriority low(THREAD_PRIORITY_LOWEST);
        run();
    };
    boundaries.mat_tilt_log = [log = std::move(log)](const std::string& line) {
        if (log) log(line);
    };
}

// Where the two bodies sit now, for the words of a one-camera capture's rows (#463). The setup of a one-camera capture is empty and its view
// carries no condition, so the placement now (the one the session's own words for the camera use) goes in the request's own field: the
// words of its rows name the cameras by the side they sit on, as the rows of a pair capture do. A stage 2 session that cannot say leaves it
// empty (today's placement). Nothing that decides reads the field. This stands outside FreezeProductCaptureWith: that function picks the
// bodies by alias and names no placement (tests/rig_layout_source_tests.cmake, 2).
template<class Stage2Session>
inline void NoteWhereTheBodiesSitForWords([[maybe_unused]] Stage2Session& stage, [[maybe_unused]] WpdAgentCapturePurpose purpose,
    [[maybe_unused]] WpdAgentStillCaptureRequest& request) noexcept {
    if constexpr (requires(Stage2Session& s) { s.RigView().placement; }) {
        if (IsOneCameraCapture(purpose)) {
            try {
                request.rig_placement = stage.RigView().placement;
            } catch (...) {}
        }
    }
}

// The freezing of a capture: the frozen view that `freeze_view` gives for the serial the person saw, the request of `purpose` and the job
// that the session runs and finishes. The same for every purpose (the capture path does not change for a calibration shot). Only a pair
// capture gives its verified review to the frozen runtime (ShouldApplyVerifiedReview); for every other purpose the frozen runtime ends its
// capture at the finish. A one-camera capture (`purpose` one_camera, `one_camera_target` 0 or 1) runs RunWpdAgentStillCaptureOne and
// applies no photo correction at its finish. `freeze_view` is the stage 2 session's freeze for the kind of capture (FreezeStillView for a
// pair, the calibration and the one-camera capture with the entrance that the session gives each), so that this function does not take the
// live position machine in a way of its own.
template<class Stage2Session, class FreezeView, class ReadRegistration, class MapDigest>
[[nodiscard]] std::optional<WpdAgentStillCaptureJob> FreezeProductCaptureWith(Stage2Session& stage, const FreezeView& freeze_view,
    const record_store::RunId& id, const std::vector<std::string>& aliases, std::string_view digest,
    WpdAgentStillClock::time_point deadline, std::uint32_t seen_serial, WpdAgentCapturePurpose purpose, int one_camera_target,
    const record_store::TrustedRecordRoot& root, const WpdAgentProductStillHost& host,
    const ReadRegistration& read_registration, const MapDigest& map_digest) {
    if (aliases != std::vector<std::string>{"CAM-A", "CAM-B"}) return std::nullopt;
    if (IsOneCameraCapture(purpose) != (one_camera_target == 0 || one_camera_target == 1)) return std::nullopt;
    const auto registered = read_registration();
    if (!registered || registered->map_sha256 != digest) return std::nullopt;
    auto view = freeze_view(seen_serial);
    if (!view) return std::nullopt;
    const auto frozen_runtime = view->runtime;
    try {
        // Which bodies the session found is the frozen view's alone (#460); a pair capture and a calibration shot need both. The session does
        // not give such a view a body that is missing, so this is the last stop: the frozen position machine takes its capture back.
        if (!IsOneCameraCapture(purpose) && !(view->present[0] && view->present[1])) {
            if (frozen_runtime) frozen_runtime->EndCapture();
            return std::nullopt;
        }
        // A one-camera capture composes nothing, so it needs no drawn view or placement of the frozen view: its setup is empty.
        // A view frozen while C is decided not to be drawn (no_picture) carries the geometry for the capture instead of a drawn plan; a
        // stage session whose view has no such member (a test's) never has one.
        std::optional<AgentUndrawableGeometry> undrawn;
        if constexpr (requires { view->no_picture; }) undrawn = view->no_picture;
        auto setup = IsOneCameraCapture(purpose) ? WpdAgentStillCaptureSetup{}
                                                 : CaptureSetupFromFrozenView(view->condition, view->drawn.get(), view->grant, undrawn);
        // The result's rows name the button "自動調整" exactly when this Agent has it (the entrance of the estimate was given).
        setup.estimate_button = stage.EstimateConnected();
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, std::string(digest), deadline, std::move(setup), purpose,
            one_camera_target};
        request.present = view->present;
        // The words of a one-camera capture's rows say where the two bodies sit now. Nothing that decides reads it.
        NoteWhereTheBodiesSitForWords(stage, purpose, request);
        // The estimate just before the shot decided nothing (the view's own copy, read when it froze); a stage session whose view has no such
        // member (a test's) never has one.
        bool estimate_not_decided = false;
        std::vector<std::string> estimate_reasons;
        if constexpr (requires { view->estimate_not_decided; view->estimate_not_decided_reasons; }) {
            estimate_not_decided = view->estimate_not_decided && ShouldApplyVerifiedReview(purpose);
            estimate_reasons = view->estimate_not_decided_reasons;
        }
        using Review = a0::m2::experimental::SavedFixedCompositeRegistration;
        auto verified_review = std::make_shared<std::optional<Review>>();
        WpdAgentStillCaptureJob job;
        // #426: the sessions this capture borrows from the Live workers, when the host lends them (job.take_loan). Only the job holds
        // the slot. `lendable` is the frozen view's word on which bodies the session found: each of them has to be lent, or none is.
        auto loan_slot = std::make_shared<ProductStillLoan>();
        [[maybe_unused]] const auto lendable = request.present;
        job.run = [request=std::move(request), ids=std::move(view->ids), hashes=registered->identities,
            unentered=view->unentered_presses, root, host, map_digest, estimate_not_decided, estimate_reasons=std::move(estimate_reasons),
            verified_review, loan_slot](CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
            // Whatever way the capture leaves, every borrowed session is back with its worker before the run of the job ends.
            struct LoanEnd {
                ProductStillLoan& slot;
                ~LoanEnd() { (void)slot.ReturnAll(); }
            } loan_end{*loan_slot};
            WpdAgentStillCaptureBoundaries io;
            // The camera transaction is over: the borrowed sessions go back before anything is composed.
            io.transaction_ended = [&] {
                if (loan_slot->ReturnAll()) LogWpdCapture(host.log, {{"stage", "live_loan"}, {"outcome", "returned"}});
            };
            io.current_registration_digest = map_digest;
            io.settings_write_hold = [] { return wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold().BlocksCapture(); };
            io.log = host.log;
            bool result_transfer_failed = false;
            io.verified_review = [&](const Review& report) {
                try { verified_review->emplace(report); }
                catch (...) { result_transfer_failed = true; }
            };
            io.open = [&](std::string_view alias, ProductCaptureSession) {
                if (control.close_unconfirmed.load() || map_digest() != request.registration_digest ||
                    control.stop_requested.load())
                    throw std::runtime_error("camera binding or capture admission changed");
                const auto index = alias == "CAM-A" ? 0U : alias == "CAM-B" ? 1U : 2U;
                if (index >= ids.size()) throw std::runtime_error("unknown camera alias");
                // A body that Live View did not find is never opened (#460). Nothing here decides that from a failed open.
                if (!request.present[index]) throw std::runtime_error("camera was not present");
                auto port = std::make_shared<NativeStillPort>(control, request.deadline, host);
                // #426: with sessions lent to this capture, every body is sent to through its lent session and none is opened (a body
                // that was not lent refuses in Adopt). Without a loan every body is opened, as before. Never one of each.
                if (loan_slot->Active()) {
                    auto* fault = &control.live_fault[index];
                    port->Adopt(loan_slot, index, hashes[index], fault);
                    return WpdAgentStillPort{[port, fault](IPortableDeviceValues* values) {
                            auto reply = port->Exchange(values);
                            if (BorrowedSessionFaulted(reply)) fault->store(true);
                            return reply;
                        },
                        [port] { return port->Owns(); }, [port] { return port->Close(); }, [port] { return port->CanSend(); }, true};
                }
                port->Open(ids[index], hashes[index]);
                return WpdAgentStillPort{[port](auto* values) { return port->Exchange(values); },
                    [port] { return port->Owns(); }, [port] { return port->Close(); }, [port] { return port->CanSend(); }};
            };
            auto completion = IsOneCameraCapture(request.purpose) ? RunWpdAgentStillCaptureOne(request, io, root, holds, control)
                                                                  : RunWpdAgentStillCapture(request, io, root, holds, control);
            if (result_transfer_failed) completion.may_restart = false;
            AddUnenteredPressRow(completion, unentered, !IsOneCameraCapture(request.purpose));
            AddEstimateNotDecidedRow(completion, estimate_not_decided, estimate_reasons);
            return completion;
        };
        job.finish = [&stage, frozen_runtime, verified_review, purpose](const WpdAgentStillCaptureCompletion&) {
            FinishProductCapture(stage, frozen_runtime, *verified_review, purpose);
        };
        // #426: the lend, for a stage 2 session that can lend. The host calls it once the workers are parked (the wait answered Held),
        // right before it starts the run. Each session is kept only when the identity its worker read at the open is the one registered
        // for the body; every body the frozen view found has to be lent, or everything goes back and the answer is false (the capture
        // is then taken with closed sessions, never refused for it). TakeProductStillLoan is that lend.
        if constexpr (kStageLendsLiveSessions<Stage2Session>) {
            job.take_loan = [&stage, loan_slot, registered_now = registered->identities, lendable, log = host.log] {
                const bool lent = TakeProductStillLoan(stage, *loan_slot, registered_now, lendable);
                LogWpdCapture(log, {{"stage", "live_loan"}, {"outcome", lent ? "lent" : "not_lent"}});
                return lent;
            };
            job.return_loan = [loan_slot] { (void)loan_slot->ReturnAll(); };
        }
        return job;
    } catch (...) {
        if (frozen_runtime) frozen_runtime->EndCapture();
        throw;
    }
}

// The freezing of a pair capture or of a calibration shot: the stage 2 session's FreezeStillView. A one-camera purpose is refused here: its
// freeze is FreezeProductOneCamera.
template<class Stage2Session, class ReadRegistration, class MapDigest>
[[nodiscard]] std::optional<WpdAgentStillCaptureJob> FreezeProductCapture(Stage2Session& stage, const record_store::RunId& id,
    const std::vector<std::string>& aliases, std::string_view digest, WpdAgentStillClock::time_point deadline, std::uint32_t seen_serial,
    WpdAgentCapturePurpose purpose, const record_store::TrustedRecordRoot& root, const WpdAgentProductStillHost& host,
    const ReadRegistration& read_registration, const MapDigest& map_digest) {
    if (IsOneCameraCapture(purpose)) return std::nullopt;
    return FreezeProductCaptureWith(stage, [&stage](std::uint32_t serial) { return stage.FreezeStillView(serial); }, id, aliases, digest,
        deadline, seen_serial, purpose, -1, root, host, read_registration, map_digest);
}

// The freezing of a one-camera capture of body `target` (0 is CAM-A, 1 is CAM-B). `freeze_view` is the stage 2 session's freeze for it: it
// gives the same view as FreezeStillView, and it does not stop the live position machine P (nothing of a one-camera capture is composed or
// corrected from the photos); the presses that are waiting to be taken by hand are dropped and counted in `unentered_presses`. The finish
// applies no verified review (ShouldApplyVerifiedReview is false for the purpose), and it ends the capture of the view's `runtime` when the
// view has one, as it does for a calibration shot: a view of a freeze that did not begin a capture on P has no `runtime`, and then its
// `drawn` and `grant` are not read either (the setup of a one-camera capture is empty). Nothing of the stage 2 session is called until a
// boundary of the session gives this function its `freeze_view`.
template<class Stage2Session, class FreezeView, class ReadRegistration, class MapDigest>
[[nodiscard]] std::optional<WpdAgentStillCaptureJob> FreezeProductOneCamera(Stage2Session& stage, const FreezeView& freeze_view,
    const record_store::RunId& id, const std::vector<std::string>& aliases, std::string_view digest,
    WpdAgentStillClock::time_point deadline, std::uint32_t seen_serial, int target, const record_store::TrustedRecordRoot& root,
    const WpdAgentProductStillHost& host, const ReadRegistration& read_registration, const MapDigest& map_digest) {
    return FreezeProductCaptureWith(stage, freeze_view, id, aliases, digest, deadline, seen_serial, WpdAgentCapturePurpose::one_camera,
        target, root, host, read_registration, map_digest);
}

} // namespace wpd_agent_product_still_detail
// The host installs the boundaries of the rig layout record with this (#463); its body stays with the other helpers above.
using wpd_agent_product_still_detail::InstallAgentRigLayout;

// Registration reads return the same pinned byte snapshot used by the hold
// reader. A separate read of an identity-map pathname cannot supply identities.
template<class Stage2Session, class ReadRegistration>
WpdAgentStage3Boundaries<Stage2Session> MakeWpdAgentProductStillBoundaries(
    record_store::TrustedRecordRoot root, WpdAgentProductStillHost host, ReadRegistration read_registration) {
    using namespace wpd_agent_product_still_detail;
    WpdAgentStage3Boundaries<Stage2Session> boundaries{root};
    const auto map_digest = [read_registration] {
        const auto registration = read_registration();
        return registration ? registration->map_sha256 : std::string{};
    };
    boundaries.registration_map_digest = map_digest;
    boundaries.capture_ready = [](Stage2Session& stage) { return stage.CanFreezeStillView(); };
    boundaries.capture_lifetime_permits = [host] {
        return host.parent_alive && host.parent_alive() && host.expires - WpdAgentStillClock::now() >
            std::chrono::seconds{180} + kWpdAgentStillCloseBudget;
    };
    boundaries.request_capture_stop = [](Stage2Session& stage) { return stage.BeginStillClose(); };
    boundaries.capture_log = host.log;
    // The free room of the disk that holds the capture records (#469). The store asks the system; this file names no such call.
    boundaries.capture_room = [root] { return record_store::RecordVolumeFreeBytes(root); };
    boundaries.return_to_automatic = [](Stage2Session& stage, std::uint32_t seen_serial) { return stage.ReturnToAutomatic(seen_serial); };
    // "自動調整" (#437): the stage 2 session's button, which estimates only when the main gave it the entrance of the estimate.
    boundaries.auto_adjust_available = [](Stage2Session& stage) { return stage.EstimateAvailable(); };
    boundaries.auto_adjust = [](Stage2Session& stage, std::uint32_t seen_serial) { return stage.AskEstimate(seen_serial); };
    boundaries.capture_closed = [](Stage2Session& stage) { return ProductCaptureClosed(stage); };
    boundaries.freeze_capture = [root, host, read_registration, map_digest](Stage2Session& stage, const record_store::RunId& id,
        const std::vector<std::string>& aliases, std::string_view digest, WpdAgentStillClock::time_point deadline,
        std::uint32_t seen_serial) -> std::optional<WpdAgentStillCaptureJob> {
        return FreezeProductCapture(stage, id, aliases, digest, deadline, seen_serial, WpdAgentCapturePurpose::pair, root, host,
            read_registration, map_digest);
    };
    boundaries.freeze_calibration_capture = [root, host, read_registration, map_digest](Stage2Session& stage, const record_store::RunId& id,
        const std::vector<std::string>& aliases, std::string_view digest, WpdAgentStillClock::time_point deadline,
        std::uint32_t seen_serial, WpdAgentCapturePurpose purpose) -> std::optional<WpdAgentStillCaptureJob> {
        if (purpose != WpdAgentCapturePurpose::calibration_mat && purpose != WpdAgentCapturePurpose::calibration_drawing) return std::nullopt;
        return FreezeProductCapture(stage, id, aliases, digest, deadline, seen_serial, purpose, root, host, read_registration, map_digest);
    };
    // The one-camera capture (#351): only a stage 2 session that gives FreezeStillViewOneCamera has it; the boundary stays empty for any other.
    // Its readiness asks the bodies only (CanFreezeStillViewOneCamera), not the drawn composite that a pair capture waits for.
    if constexpr (requires(Stage2Session& stage) { stage.FreezeStillViewOneCamera(); stage.CanFreezeStillViewOneCamera(); }) {
        boundaries.capture_ready_one_camera = [](Stage2Session& stage) { return stage.CanFreezeStillViewOneCamera(); };
        boundaries.freeze_one_camera = [root, host, read_registration, map_digest](Stage2Session& stage, const record_store::RunId& id,
            const std::vector<std::string>& aliases, std::string_view digest, WpdAgentStillClock::time_point deadline,
            std::uint32_t seen_serial, int target) -> std::optional<WpdAgentStillCaptureJob> {
            return FreezeProductOneCamera(stage, [&stage](std::uint32_t) { return stage.FreezeStillViewOneCamera(); }, id, aliases, digest,
                deadline, seen_serial, target, root, host, read_registration, map_digest);
        };
    }
    boundaries.before_capture_restart = [host] {
        if (!host.parent_alive || !host.parent_alive() || WpdAgentStillClock::now() >= host.expires || !host.log)
            throw std::runtime_error("capture restart unavailable");
        host.log("capture_live_restart=1");
    };
    // The hand adjustment of the result (#445): the check of a hand step on the condition the capture composed with, through a cover gate of
    // its own, so that a check of the result screen never waits for the live view's check (and the other way). The gate lives as long as
    // the last check made with it.
    boundaries.result_hand_checker = [](const a0::m2::experimental::LoadedFixedCompositeConditionV3& loaded) -> LiveHandChecker {
        auto gate = std::make_shared<LiveCoverGate>();
        auto check = MakeLiveHandChecker(loaded, *gate);
        return [gate, check = std::move(check)](const a0::m2::experimental::RegisteredMapping& hand_base,
            const a0::m2::experimental::HandCounts& total) { return check(hand_base, total); };
    };
    // Live View is kept stopped while a result is on the screen (#449): the one start that a capture sends when it ends is kept and sent
    // when a person puts the result away (the press DismissResult) or opens the calibration from it. Only the operator app's Agent has it.
    boundaries.hold_live_for_result = true;
    AddMatTiltBoundaries(boundaries, host.log);
    return boundaries;
}

// The capture that borrows the open Live View sessions (#426, ADR-0044): the four boundaries of the stage 3 session that ask the stage 2
// session for the hold and end it. Installed only by the build that has the capture with Live View open; without them the session
// stops and closes Live View before every capture, as before. A stage 2 session that cannot lend does not compile here: a build
// that has the option and installs nothing would take every capture with closed sessions and say nothing of it.
//   capture_hold_begin   asks the workers to park; false: not possible now, the session takes the close of before
//   capture_hold_cancel  ends a hold that was asked or answered, by the close of before (capture_closed is polled afterwards)
//   capture_loan_end     ends the loan after the camera transaction, by the close of before (capture_closed is polled afterwards);
//                        the answer says whether Live View went on without a close, which this build never does
//   capture_loan_abort   ends a hold or a loan by the stop of Live View at once, when the capture cannot go on; nothing is polled
template<class Stage2Session>
void InstallWpdAgentLiveOpenCapture(WpdAgentStage3Boundaries<Stage2Session>& boundaries) {
    static_assert(wpd_agent_product_still_detail::kStageLendsLiveSessions<Stage2Session>,
        "the capture with Live View open needs a stage 2 session whose cameras can lend their open sessions");
    boundaries.capture_hold_begin = [](Stage2Session& stage) { return stage.BeginStillHold(); };
    boundaries.capture_hold_cancel = [](Stage2Session& stage) { (void)stage.EndStillLoan(); };
    boundaries.capture_loan_end = [](Stage2Session& stage, bool) {
        (void)stage.EndStillLoan();
        return false;
    };
    boundaries.capture_loan_abort = [](Stage2Session& stage) { stage.AbortStillLoan(); };
}

// How the worker of the live registration (the estimate and the bake of the live C) runs in the camera agent: at the priority of the one place that
// every host reads (kLiveRegistrationWorkerPriority), set on the worker's own thread for as long as it runs. The stage 2 session takes it as a
// boundary (WpdAgentStage2Boundaries::live_worker_run), so that its lanes hold no thread priority of the system.
[[nodiscard]] inline std::function<void(const std::function<void()>&)> MakeWpdAgentLiveWorkerRun() {
    return [](const std::function<void()>& run) {
        std::optional<ScopedThreadPriority> lowered;
        if constexpr (kLiveRegistrationWorkerPriority == LiveWorkerPriority::below_normal) lowered.emplace(THREAD_PRIORITY_BELOW_NORMAL);
        run();
    };
}

} // namespace a0::phase0::experimental
