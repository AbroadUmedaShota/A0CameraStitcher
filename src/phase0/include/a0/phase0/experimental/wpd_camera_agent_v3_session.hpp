#pragma once

// The dormant stage 3 session. The existing stage 2 session still owns Live View, its workers, and the drawing lanes.
#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/d810_capture_block_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <ranges>
#include <type_traits>
#include <unordered_set>
#include <variant>

namespace a0::phase0::experimental {

namespace wpd_agent_v3_session_detail {
namespace text = capture_stage_text;

// This is the read-only route to the development preview's settings journal.
inline D810CaptureHoldDecision ReadKnownSettingsWriteHold() {
    const auto directory = WpdAppDataFolder() / L"settings-write";
    auto current = directory.root_path();
    for (const auto& part : directory.relative_path()) {
        if (part == L"." || part == L"..") return SettingsWriteHoldsCapture(std::nullopt, false);
        current /= part;
        const DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD error = GetLastError();
            return SettingsWriteHoldsCapture(std::nullopt, error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
        }
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return SettingsWriteHoldsCapture(std::nullopt, false);
    }
    const auto file = directory / L"journal.txt";
    const HANDLE opened = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (opened == INVALID_HANDLE_VALUE)
        return SettingsWriteHoldsCapture(std::nullopt, GetLastError() == ERROR_FILE_NOT_FOUND);
    const std::unique_ptr<void, decltype(&CloseHandle)> handle(opened, ::CloseHandle);
    BY_HANDLE_FILE_INFORMATION information{};
    constexpr DWORD maximum_bytes = 16U * 1024U * 1024U;
    if (GetFileType(handle.get()) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(handle.get(), &information) ||
        (information.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        information.nFileSizeHigh != 0 || information.nFileSizeLow > maximum_bytes) {
        return SettingsWriteHoldsCapture(std::nullopt, false);
    }
    std::string bytes(information.nFileSizeLow, '\0');
    DWORD read = 0;
    if (!bytes.empty() && (!ReadFile(handle.get(), bytes.data(), information.nFileSizeLow, &read, nullptr) ||
        read != information.nFileSizeLow)) {
        return SettingsWriteHoldsCapture(std::nullopt, false);
    }
    return SettingsWriteHoldsCapture(bytes, true);
}

inline bool ValidMapDigest(std::string_view digest) {
    return digest.size() == 64 && std::ranges::all_of(digest, [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

inline bool ValidSettingsValues(const WpdAgentCaptureSettingsValues& values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (!ProductCapturePropertyDataAllowed(kProductCaptureProperties[i].code, values[i])) return false;
    }
    return true;
}

inline bool ValidSettingsLengths(const WpdAgentCaptureSettingsValues& values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto& property = kProductCaptureProperties[i];
        if (values[i].size() < property.minimum_bytes || values[i].size() > property.maximum_bytes) return false;
    }
    return true;
}

inline std::uint32_t SettingNumber(const WpdAgentCaptureSettingsValues& values, std::uint32_t property) {
    const auto index = FindProductCaptureProperty(property) - kProductCaptureProperties.data();
    std::uint32_t number = 0;
    for (const auto byte : std::ranges::reverse_view(values[static_cast<std::size_t>(index)]))
        number = (number << 8) | byte;
    return number;
}

inline text::SettingsSummary SummarizeSettings(const WpdAgentCaptureSettingsValues& values) {
    const auto shutter = SettingNumber(values, 0x500du);
    constexpr std::uint32_t units_per_second = 10000;
    const auto divisor = std::gcd(shutter, units_per_second);
    return {SettingNumber(values, 0x500fu), shutter / divisor, units_per_second / divisor,
        SettingNumber(values, 0x5007u)};
}

inline std::optional<text::SettingDifference> SettingDifference(
    const WpdAgentCaptureSettingsValues& first, const WpdAgentCaptureSettingsValues& second) {
    constexpr std::array differences{
        std::pair{0x500eu, text::SettingDifference::ExposureMode},
        std::pair{0xd054u, text::SettingDifference::IsoAuto},
        std::pair{0x500fu, text::SettingDifference::Iso},
        std::pair{0x500du, text::SettingDifference::ShutterSpeed},
        std::pair{0x5007u, text::SettingDifference::Aperture},
        std::pair{0x5005u, text::SettingDifference::WhiteBalance},
        std::pair{0x500bu, text::SettingDifference::Metering}};
    for (const auto& [property, difference] : differences) {
        const auto index = static_cast<std::size_t>(FindProductCaptureProperty(property) - kProductCaptureProperties.data());
        if (first[index] != second[index]) return difference;
    }
    return std::nullopt;
}

inline std::string_view RefusalText(WpdAgentV3PressCode code) {
    const auto name = WpdAgentV3PressCodeName(code);
    const auto found = std::ranges::find(text::kPressRefusals, name, &text::Refusal::code);
    return found == text::kPressRefusals.end() ? std::string_view{} : found->text;
}

inline std::vector<WpdAgentV3PressRefusalText> PressRefusals() {
    std::vector<WpdAgentV3PressRefusalText> result;
    for (std::size_t i = 0; i < kWpdAgentV3PressCodeNames.size(); ++i) {
        const auto code = static_cast<WpdAgentV3PressCode>(i);
        result.push_back({code, std::string(RefusalText(code))});
    }
    return result;
}

template<class RowsRange>
inline std::vector<WpdAgentV3Row> Rows(const RowsRange& rows) {
    std::vector<WpdAgentV3Row> result;
    for (const auto& row : rows) result.push_back({std::string(row.kind), row.text});
    return result;
}

inline WpdAgentV3Confirm Confirm(const text::Confirmation& confirm) {
    return {std::string(confirm.text), std::string(confirm.accept), std::string(confirm.cancel)};
}

inline WpdAgentV3HoldKind HoldKind(CameraHoldKind kind) {
    switch (kind) {
    case CameraHoldKind::power_cycle: return WpdAgentV3HoldKind::PowerCycle;
    case CameraHoldKind::card_check: return WpdAgentV3HoldKind::CardCheck;
    case CameraHoldKind::records_missing: return WpdAgentV3HoldKind::RecordsMissing;
    case CameraHoldKind::registration_changed: return WpdAgentV3HoldKind::RegistrationChanged;
    case CameraHoldKind::unknown_record: return WpdAgentV3HoldKind::UnknownRecord;
    }
    throw std::logic_error("unknown capture hold kind");
}

inline WpdAgentV3HoldCause HoldCause(CameraHoldCause cause) {
    switch (cause) {
    case CameraHoldCause::in_flight: return WpdAgentV3HoldCause::InFlight;
    case CameraHoldCause::import_incomplete: return WpdAgentV3HoldCause::ImportIncomplete;
    case CameraHoldCause::shutter_uncertain: return WpdAgentV3HoldCause::ShutterUncertain;
    case CameraHoldCause::object_after_failure: return WpdAgentV3HoldCause::ObjectAfterFailure;
    case CameraHoldCause::object_at_preflight: return WpdAgentV3HoldCause::ObjectAtPreflight;
    case CameraHoldCause::card_image: return WpdAgentV3HoldCause::CardImage;
    case CameraHoldCause::record_unreadable: return WpdAgentV3HoldCause::RecordUnreadable;
    }
    throw std::logic_error("unknown capture hold cause");
}

inline WpdAgentV3Hold DescribeHold(const CameraHold& hold) {
    const auto kind = HoldKind(hold.kind);
    const auto cause = hold.cause ? std::optional{HoldCause(*hold.cause)} : std::nullopt;
    const auto recovery = hold.recovery == CameraHoldRecovery::power_cycle_and_card_check
        ? text::HoldRecovery::PowerCycleAndCardCheck : text::HoldRecovery::Standard;
    const auto described = text::DescribeHold(static_cast<text::HoldKind>(kind),
        cause ? std::optional{static_cast<text::HoldCause>(*cause)} : std::nullopt,
        hold.alias ? std::string_view(*hold.alias) : std::string_view{}, recovery);
    if (!described) throw std::logic_error("capture hold has no display text");
    return {hold.alias, kind, cause, static_cast<std::uint32_t>(hold.hold_serial),
        Rows(described->rows), Rows(described->result_rows), std::string(described->action), Confirm(described->confirm)};
}

inline std::optional<WpdAgentV3PressCode> ReleaseRefusal(ReleaseCameraHoldResult result) {
    using Code = WpdAgentV3PressCode;
    switch (result) {
    case ReleaseCameraHoldResult::released: return std::nullopt;
    case ReleaseCameraHoldResult::hold_changed: return Code::HoldChanged;
    case ReleaseCameraHoldResult::hold_not_found: return Code::HoldNotFound;
    case ReleaseCameraHoldResult::hold_move_failed: return Code::HoldMoveFailed;
    case ReleaseCameraHoldResult::live_running: return Code::LiveRunning;
    case ReleaseCameraHoldResult::capture_running: return Code::CaptureRunning;
    case ReleaseCameraHoldResult::hold_record_unreadable: return Code::HoldRecordUnreadable;
    }
    return Code::HoldMoveFailed;
}

inline std::string_view StateReason(text::StateReason reason) {
    return text::DescribeStateReason(reason);
}

// The pipe's placement from the machine's view (LivePlacementView): fixed-condition, manual, after-capture; none for no view, and for
// auto-start and auto-button (the operator app never makes them; the stage 2 session logs them once). The serial is capped at
// kWpdAgentV3MaxCounter, and is 0 with none. A template of the view, so that this header does not read the headers of the live position
// (a host of a stage 2 session without a position machine never calls it).
template<class View>
[[nodiscard]] inline WpdAgentV3Placement PlacementOf(const std::optional<View>& view) {
    if (!view) return {};
    using Source = std::remove_cvref_t<decltype(view->source)>;
    WpdAgentV3Placement placement;
    switch (view->source) {
    case Source::fixed_condition: placement.source = WpdAgentV3PlacementSource::FixedCondition; break;
    case Source::manual: placement.source = WpdAgentV3PlacementSource::Manual; break;
    case Source::after_capture: placement.source = WpdAgentV3PlacementSource::AfterCapture; break;
    default: return {};
    }
    placement.serial = static_cast<std::uint32_t>((std::min<std::uint64_t>)(view->serial, kWpdAgentV3MaxCounter));
    return placement;
}

// What the level row of a camera says about its tilt against the mat, from the camera's record. For display only: nothing that decides
// reads it. A value gives its state (parallel, tilted, beyond) and the arrow of its direction, in the picture's own up, down, left
// and right; a measurement that gave no value gives refused and its words; no measurement yet, or one that runs with no value before it,
// gives none with no words (the agreement says none has no sentence). The words are the display part's, which says how long ago the
// pictures were taken and never a time of day.
inline WpdAgentV3PhotoTilt PhotoTiltOf(const a0::m2::experimental::grid_sheet_tilt_display::MatTiltRecord& record,
    a0::m2::experimental::grid_sheet_tilt_display::MatTiltClock::time_point now) {
    namespace display = a0::m2::experimental::grid_sheet_tilt_display;
    WpdAgentV3PhotoTilt tilt;
    if (!record.last && (record.measuring || !record.refused)) return tilt;
    const auto words = display::MatTiltTextOf(record, now);
    for (const auto* line : {&words.first, &words.second})
        if (!line->empty()) tilt.text.push_back(*line);
    if (!record.last) {
        tilt.state = WpdAgentV3PhotoTiltState::Refused;
    } else {
        const auto& value = record.last->result;
        tilt.old = record.stale;
        switch (value.state) {
        case display::MatTiltState::parallel:
            tilt.state = WpdAgentV3PhotoTiltState::Parallel;
            tilt.figure = WpdAgentV3PhotoTiltFigure::Dot;
            break;
        case display::MatTiltState::tilted:
        case display::MatTiltState::beyond_range:
            tilt.state = value.state == display::MatTiltState::tilted ? WpdAgentV3PhotoTiltState::Tilted : WpdAgentV3PhotoTiltState::Beyond;
            if (value.direction) {
                switch (*value.direction) {
                case display::MatTiltDirection::up: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowUp; break;
                case display::MatTiltDirection::up_right: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowUpRight; break;
                case display::MatTiltDirection::right: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowRight; break;
                case display::MatTiltDirection::down_right: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowDownRight; break;
                case display::MatTiltDirection::down: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowDown; break;
                case display::MatTiltDirection::down_left: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowDownLeft; break;
                case display::MatTiltDirection::left: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowLeft; break;
                case display::MatTiltDirection::up_left: tilt.figure = WpdAgentV3PhotoTiltFigure::ArrowUpLeft; break;
                }
            }
            break;
        case display::MatTiltState::not_measured:
            return {};
        }
    }
    // A sentence the pipe does not allow would make the whole state unreadable: the row says nothing instead.
    if (tilt.text.empty() || tilt.text.size() > kWpdAgentV3MaxPhotoTiltLines ||
        std::ranges::any_of(tilt.text, [](const std::string& line) { return !IsWpdAgentV3DisplayText(line); }))
        return {};
    return tilt;
}
} // namespace wpd_agent_v3_session_detail

// What the stage 4 session reads to fill the facts of the calibration flow. Every field is computed in CalibrationFacts() alone.
struct WpdAgentStage3CalibrationFacts {
    bool capture_running{};          // a capture runs, or the close of the last one was not confirmed
    bool live_running{};             // every camera live (allLive) and the close of the last capture was confirmed
    bool composite_ready{};          // CaptureRefusal's `ready` (the drawn view can be frozen; true when no condition is drawn)
    bool hold_record_unreadable{};
    bool camera_hold{};
    bool settings_write_hold{};
    bool sessions_closed{};          // allStopped (SessionsClosed): the job's live_view_stopped and the commit's check 4
    std::string registration_sha256; // MapDigest()
};

template<class Stage2Session>
struct WpdAgentStage3Boundaries {
    record_store::TrustedRecordRoot root;
    // The digest of the current registered identity map, from the trusted registration reader.
    std::function<std::string()> registration_map_digest;
    std::function<D810CaptureHoldDecision()> settings_write_hold{wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold};
    // Future wiring calls the locked position runtime and gives stale presses the same hand notice as Stage 2.
    std::function<bool(Stage2Session&, std::uint32_t)> return_to_automatic;
    std::function<bool(Stage2Session&)> capture_ready;
    std::function<bool()> capture_lifetime_permits;
    std::function<std::optional<WpdAgentStillCaptureJob>(Stage2Session&, const record_store::RunId&,
        const std::vector<std::string>&, std::string_view, WpdAgentStillClock::time_point, std::uint32_t)> freeze_capture;
    std::function<void()> before_capture_restart;
    std::function<bool(Stage2Session&)> request_capture_stop;
    std::function<WpdAgentCaptureCloseProgress(Stage2Session&)> capture_closed;
    // The tilt against the mat (display only; nothing that decides reads it). Empty `measure_mat_tilt`: nothing is measured and every
    // photoTilt is none. The measuring reads one verified original and measures it; the step runs the measuring at the priority the host
    // wants (empty: as it is); the log takes one line of numbers and codes.
    MatTiltMeasureOne measure_mat_tilt;
    MatTiltLowPriority mat_tilt_low_priority;
    std::function<void(const std::string&)> mat_tilt_log;
    // The freezing of a calibration shot (stage 4): the same frozen view and job as freeze_capture, with the purpose of the shot. Empty: a
    // calibration shot is refused (compositeNotReady) and nothing is begun.
    std::function<std::optional<WpdAgentStillCaptureJob>(Stage2Session&, const record_store::RunId&, const std::vector<std::string>&,
        std::string_view, WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose)> freeze_calibration_capture;
};

template<class Stage2Session>
class WpdCameraAgentV3Session final {
public:
    template<class... Stage2Args>
    explicit WpdCameraAgentV3Session(WpdAgentStage3Boundaries<Stage2Session> boundaries, Stage2Args&&... stage2_args)
        : boundaries_(std::move(boundaries)), holds_location_(record_store::HoldsLocation::From(boundaries_.root)),
          stage2_(std::forward<Stage2Args>(stage2_args)...), mat_tilt_(boundaries_.mat_tilt_log) {
        try {
            (void)record_store::EnsureRootFolders(boundaries_.root);
        } catch (const record_store::RecordStoreError&) {
            // State reports unreadable storage through the hold reader.
        }
    }

    std::vector<std::string> RegisteredAliases() { return stage2_.RegisteredAliases(); }
    std::vector<WpdAgentV2StepSizeText> StepSizes() { return stage2_.StepSizes(); }
    auto Frame(const std::string& alias) { return stage2_.Frame(alias); }
    auto CompositeFrame() { return stage2_.CompositeFrame(); }
    void Tick() {
        stage2_.Tick();
        AdvanceCapture();
        AdvanceMatTilt();
    }
    void RequestStop() {
        if (capture_) capture_->control->ending.store(true);
        stage2_.RequestStop();
    }
    void StopAndClose() {
        if (capture_) {
            capture_->control->ending.store(true);
            auto completion = StopCompletion(capture_->id);
            if (capture_->worker.valid()) {
                const auto wait = capture_close_unconfirmed_?std::chrono::seconds{0}:kWpdAgentStillCloseBudget;
                if (capture_->worker.wait_for(wait) != std::future_status::ready) {
                    // The host exits retaining its process lease. The future
                    // and its session stay alive until that exit.
                    capture_close_unconfirmed_ = true;
                    throw std::runtime_error("capture worker did not close");
                }
                try { completion = capture_->worker.get(); }
                catch (...) {}
            }
            FinishCapture(std::move(completion), false);
        }
        stage2_.StopAndClose();
        if (capture_close_unconfirmed_) throw std::runtime_error("capture session close was not confirmed");
        // The cameras are closed and confirmed before the measuring is waited for: the measuring only reads a saved original and never
        // uses a camera or stage 2, so a long measuring must not delay the close of the cameras or the count of their close budget.
        // When the close was not confirmed, the host ends the process without running destructors and the wait is not made.
        mat_tilt_.Wait();
    }

    std::variant<WpdAgentV3StatePayload, WpdAgentV3Rejection> State() {
        using namespace wpd_agent_v3_session_detail;
        auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) return WpdAgentV3Rejection::AgentFailure;
        const auto aliases = RegisteredAliases();
        const auto digest = MapDigest();
        const auto holds = capture_ ? CameraHolds{.holds_readable=true}
            : ReadCameraHolds(holds_, holds_location_, aliases, digest);
        WpdAgentV3StatePayload state;
        state.cameras = live->cameras;
        state.composite = live->composite;
        state.placement = CurrentPlacement(*live);
        state.step_cameras = live->step_cameras;
        for (const auto& level : live->level)
            state.level.push_back({level.alias, level.position, level.mark, level.text, PhotoTiltFor(level.alias)});
        state.holds_readable = holds.holds_readable;
        for (const auto& hold : holds.holds) state.holds.push_back(DescribeHold(hold));
        state.settings = Settings(digest);
        const auto capture = CaptureRefusal(*live, holds, state.placement.serial, state.placement);
        const auto capture_reason = capture == Code::LiveNotRunning
            ? StateReason(text::StateReason::LiveRequiredForCapture)
            : capture ? RefusalText(*capture) : std::string_view{};
        state.capture.allowed = {!capture, capture, std::string(capture_reason)};
        if (capture_) {
            state.capture.status = capture_->control->stage.load();
            const auto progress = state.capture.status == WpdAgentV3CaptureStatus::StoppingLive
                ? text::Progress::StoppingLive : state.capture.status == WpdAgentV3CaptureStatus::Composing
                ? text::Progress::Composing : text::Progress::Capturing;
            auto row = text::DescribeProgress(progress);
            state.capture.rows.push_back({std::string(row.kind), std::move(row.text)});
        } else if (capture_result_) {
            state.capture.status = WpdAgentV3CaptureStatus::Ended;
            state.capture.result = capture_result_;
        }
        const auto add = [&](WpdAgentV3Press press, std::optional<WpdAgentV3PressCode> code) {
            state.presses.push_back({press, !code, code ? std::string(RefusalText(*code)) : std::string{}});
        };
        if (capture_) {
            for (const auto press : kWpdAgentV3Presses) {
                if (press == WpdAgentV3Press::CapturePair) {
                    state.presses.push_back({press, !capture, std::string(capture_reason)});
                } else add(press, press != WpdAgentV3Press::StopLive ? std::optional{Code::CaptureRunning} :
                    CanStopCapture() ? std::nullopt : std::optional{Code::LiveNotRunning});
            }
        } else {
            for (const auto& press : live->presses)
                if (capture_close_unconfirmed_ && press.press == WpdAgentV2Press::StartLive)
                    state.presses.push_back({WpdAgentV3Press::StartLive, false,
                        "カメラが閉じたことを確認できませんでした。撮影用のアプリを閉じてください"});
                else state.presses.push_back({static_cast<WpdAgentV3Press>(press.press), press.allowed, press.reason});
            state.presses.push_back({WpdAgentV3Press::CapturePair, !capture, std::string(capture_reason)});
            add(WpdAgentV3Press::ReturnToAutomatic, ReturnRefusal(*live, state.placement));
            add(WpdAgentV3Press::ReleaseCameraHold, capture_close_unconfirmed_?std::optional{Code::LiveRunning}:ReleaseAvailability(*live, holds));
            add(WpdAgentV3Press::ApproveCaptureSettings, ApprovalAvailability(state.settings.status));
        }

        if (CheckWpdAgentV3State(state, &aliases)) return WpdAgentV3Rejection::AgentFailure;
        if (!WpdAgentV3HoldsInOrder(state)) return WpdAgentV3Rejection::AgentFailure;
        visible_holds_ = holds.holds;
        return state;
    }

    // Called only by the future non-shooting preflight while the host lock is held. Pipe input never supplies these values.
    void ObservePreflightSettings(std::string_view digest, const WpdAgentCaptureSettingsValues& first,
        const WpdAgentCaptureSettingsValues& second) {
        using namespace wpd_agent_v3_session_detail;
        settings_ = {};
        if (!ValidMapDigest(digest) || digest != MapDigest() || !ValidSettingsLengths(first) || !ValidSettingsLengths(second)) return;
        if (first != second) {
            settings_.map_digest = digest;
            settings_.serial = NewSettingsSerial();
            settings_.status = WpdAgentV3SettingsStatus::Mismatch;
            settings_.difference = SettingDifference(first, second);
            return;
        }
        if (!ValidSettingsValues(first)) return;
        const auto summary = SummarizeSettings(first);
        if (summary.iso == 0 || summary.shutter_seconds_numerator == 0 || summary.aperture_hundredths == 0) return;
        settings_.map_digest = digest;
        settings_.serial = NewSettingsSerial();
        settings_.summary = summary;
        const auto record = WpdAgentCaptureApprovalRecord(digest, first);
        settings_.record.assign(record.begin(), record.end());
        settings_.status = MatchesApprovedRecord() ? WpdAgentV3SettingsStatus::Approved : WpdAgentV3SettingsStatus::NotApproved;
    }

    std::optional<WpdAgentV3PressCode> Press(const WpdAgentV3Request& request) {
        using Press = WpdAgentV3Press;
        using Code = WpdAgentV3PressCode;
        if (capture_) {
            if (request.press != Press::StopLive) return Code::CaptureRunning;
            if (!CanStopCapture()) return Code::LiveNotRunning;
            capture_->control->stop_requested.store(true);
            return std::nullopt;
        }
        if (request.press == Press::StartLive || request.press == Press::StopLive || request.press == Press::StepPosition) {
            if (capture_close_unconfirmed_ && request.press == Press::StartLive)
                throw std::runtime_error("capture session close was not confirmed");
            WpdAgentV2Request forwarded;
            forwarded.operation = WpdAgentV2Operation::Press;
            forwarded.press_id = request.press_id;
            forwarded.press = static_cast<WpdAgentV2Press>(request.press);
            forwarded.camera_alias = request.camera_alias;
            forwarded.direction = request.direction;
            forwarded.size = request.size;
            forwarded.seen_serial = request.seen_serial;
            if (stage2_.Press(forwarded)) return std::nullopt;
            return request.press == Press::StartLive ? Code::LiveRunning : Code::LiveNotRunning;
        }
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        const auto placement = CurrentPlacement(*live);
        if (request.press == Press::ReturnToAutomatic) {
            if (const auto refusal = ReturnRefusal(*live, placement)) return refusal;
            if (boundaries_.return_to_automatic(stage2_, request.seen_serial)) return std::nullopt;
            return Code::NoManualPosition;
        }
        const auto digest = MapDigest();
        if (request.press == Press::ApproveCaptureSettings) return Approve(request.seen_settings_serial, digest);
        const auto aliases = RegisteredAliases();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (request.press == Press::CapturePair) {
            if (const auto refusal = CaptureRefusal(*live, holds, request.seen_serial, placement)) return refusal;
            return BeginCapture(aliases, digest, request.seen_serial);
        }
        if (request.press == Press::ReleaseCameraHold) {
            if (capture_close_unconfirmed_) return Code::LiveRunning;
            if (const auto refusal = ReleaseAvailability(*live, holds)) return refusal;
            const auto seen = std::find_if(visible_holds_.begin(), visible_holds_.end(), [&](const CameraHold& hold) {
                return static_cast<std::uint32_t>(hold.hold_serial) == request.seen_hold_serial;
            });
            if (seen == visible_holds_.end()) return Code::HoldChanged;
            return wpd_agent_v3_session_detail::ReleaseRefusal(ReleaseCameraHold(
                holds_, holds_location_, aliases, digest, seen->hold_serial, false, SessionsClosed(*live), seen->recovery));
        }
        throw std::logic_error("unknown stage 3 press");
    }

    // The facts of the calibration flow, every field from this one function. When the stage 2 state cannot be read every fact is on the
    // side that refuses (a capture runs, Live does not, the holds cannot be read).
    [[nodiscard]] WpdAgentStage3CalibrationFacts CalibrationFacts() {
        WpdAgentStage3CalibrationFacts facts;
        facts.registration_sha256 = MapDigest();
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) {
            facts.capture_running = true;
            facts.hold_record_unreadable = true;
            facts.settings_write_hold = true;
            return facts;
        }
        const auto placement = CurrentPlacement(*live);
        CameraHolds holds{.holds_readable = true};
        if (!capture_) {
            try { holds = ReadCameraHolds(holds_, holds_location_, RegisteredAliases(), facts.registration_sha256); }
            catch (...) { holds = CameraHolds{.holds_readable = false}; }
        }
        facts.capture_running = capture_.has_value() || capture_close_unconfirmed_;
        facts.live_running = !capture_close_unconfirmed_ && Live(*live);
        facts.composite_ready = CaptureReady(*live, placement, facts.live_running);
        facts.hold_record_unreadable = !holds.holds_readable;
        facts.camera_hold = !holds.holds.empty();
        facts.settings_write_hold = SettingsWriteBlocked();
        facts.sessions_closed = SessionsClosed(*live);
        return facts;
    }

    // A calibration shot. Admitted by the same refusal function as CapturePair (WpdAgentV3CapturePairRefusal: capture running, holds, Live,
    // the composite, the settings write hold, the lifetime of a capture) with the seen serial taken as P's own; begins the capture of `purpose`
    // through freeze_calibration_capture and the same BeginCapture. A refusal is a code of the CapturePair table and changes nothing.
    [[nodiscard]] std::optional<WpdAgentV3PressCode> BeginCalibrationCapture(WpdAgentCapturePurpose purpose) {
        if (purpose != WpdAgentCapturePurpose::calibration_mat && purpose != WpdAgentCapturePurpose::calibration_drawing)
            throw std::logic_error("a calibration shot has the purpose of one of the two shots");
        if (capture_) return Code::CaptureRunning;
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        const auto placement = CurrentPlacement(*live);
        const auto digest = MapDigest();
        const auto aliases = RegisteredAliases();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (const auto refusal = CaptureRefusal(*live, holds, placement.serial, placement)) return refusal;
        if (!boundaries_.freeze_calibration_capture) return Code::CompositeNotReady;
        // The result before this shot is cleared when the shot is accepted; a refusal leaves it as it was.
        auto previous_result = std::move(capture_result_);
        const auto previous_purpose = result_purpose_;
        ClearCaptureResult();
        calibration_shot_.reset();
        const auto refused = BeginCapture(aliases, digest, placement.serial, purpose);
        if (refused) {
            capture_result_ = std::move(previous_result);
            result_purpose_ = previous_purpose;
        }
        return refused;
    }

    // The end of the last calibration shot, once (FinishCapture keeps it).
    [[nodiscard]] std::optional<WpdAgentCalibrationShot> TakeCalibrationShot() {
        auto shot = std::move(calibration_shot_);
        calibration_shot_.reset();
        return shot;
    }

    // The purpose of the capture that runs, or of the result that is shown; empty when there is neither.
    [[nodiscard]] std::optional<WpdAgentCapturePurpose> CapturePurpose() const {
        if (capture_) return capture_->purpose;
        if (capture_result_) return result_purpose_.value_or(WpdAgentCapturePurpose::pair);
        return std::nullopt;
    }

    // Starts Live once, as FinishCapture does after a complete pair capture (holds readable and none, before_capture_restart, one StartLive).
    // The stage 4 session calls it for the flow's resume_live. False: not started.
    bool ResumeLiveOnce() {
        if (capture_ || capture_close_unconfirmed_ || !boundaries_.before_capture_restart) return false;
        return RestartLiveAfterCapture();
    }

    // The composite the desk made (purpose calibration_decided, or calibration_drawing for a shot that only a deadline or a hold stopped),
    // shown as the capture's result (status Ended). The calibration shot that is accepted clears the result before it (ClearCaptureResult).
    void ShowCalibrationResult(WpdAgentV3Result result, WpdAgentCapturePurpose purpose) {
        capture_result_ = std::move(result);
        result_purpose_ = purpose;
    }
    void ClearCaptureResult() {
        capture_result_.reset();
        result_purpose_.reset();
    }

    // The stage 2 session, for the stage 4 session that composes this one (the condition in force, the position runtime). Not a way around
    // the capture path: nothing here begins a capture.
    [[nodiscard]] Stage2Session& Stage2() noexcept { return stage2_; }

private:
    using Code = WpdAgentV3PressCode;
    struct ActiveCapture {
        record_store::RunId id;
        WpdAgentStillClock::time_point deadline;
        WpdAgentStillClock::time_point live_close_deadline;
        WpdAgentStillCaptureJob job;
        std::shared_ptr<WpdAgentStillCaptureControl> control{std::make_shared<WpdAgentStillCaptureControl>()};
        std::future<WpdAgentStillCaptureCompletion> worker;
        WpdAgentCapturePurpose purpose{WpdAgentCapturePurpose::pair};
    };
    struct SettingsRead {
        WpdAgentV3SettingsStatus status{WpdAgentV3SettingsStatus::Unread};
        std::uint32_t serial{};
        std::string map_digest;
        std::optional<capture_stage_text::SettingsSummary> summary;
        std::optional<capture_stage_text::SettingDifference> difference;
        std::vector<unsigned char> record;
    };

    std::string MapDigest() const {
        try {
            auto digest = boundaries_.registration_map_digest();
            if (wpd_agent_v3_session_detail::ValidMapDigest(digest)) return digest;
        } catch (...) {
            // A path or other caller detail must never be reported to the pipe.
        }
        return {};
    }

    static bool Live(const WpdAgentV2StatePayload& state) {
        return !state.cameras.empty() && std::ranges::all_of(state.cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Live;
        });
    }

    static bool SessionsClosed(const WpdAgentV2StatePayload& state) {
        // V2 allows a new start only once it can prove no run, start, or uncertain close remains.
        return !state.cameras.empty() && std::ranges::all_of(state.cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Stopped;
        }) && std::ranges::any_of(state.presses, [](const auto& press) {
            return press.press == WpdAgentV2Press::StartLive && press.allowed;
        });
    }

    static std::optional<Code> ReleaseAvailability(const WpdAgentV2StatePayload& state, const CameraHolds& holds) {
        if (!SessionsClosed(state)) return Code::LiveRunning;
        if (!holds.holds_readable) return Code::HoldRecordUnreadable;
        if (holds.holds.empty()) return Code::HoldNotFound;
        return std::nullopt;
    }

    std::optional<Code> ReturnRefusal(const WpdAgentV2StatePayload& state, const WpdAgentV3Placement& placement) const {
        if (!Live(state)) return Code::LiveNotRunning;
        if (placement.source != WpdAgentV3PlacementSource::Manual || !boundaries_.return_to_automatic)
            return Code::NoManualPosition;
        return std::nullopt;
    }

    // The placement that the state says and the presses are judged by: the machine's view when the stage 2 session has one (the product),
    // which can say after-capture; else the stage 2 placement as it is (a camera-free stage 2 of a test).
    WpdAgentV3Placement CurrentPlacement(const WpdAgentV2StatePayload& live) {
        if constexpr (requires(Stage2Session& stage) { stage.PlacementView(); }) {
            (void)live;
            return wpd_agent_v3_session_detail::PlacementOf(stage2_.PlacementView());
        } else {
            return {static_cast<WpdAgentV3PlacementSource>(live.placement.source), live.placement.serial};
        }
    }

    bool SettingsWriteBlocked() const {
        try {
            return boundaries_.settings_write_hold().BlocksCapture();
        } catch (...) {
            return true;
        }
    }

    bool CaptureConnected() const {
        return boundaries_.capture_ready && boundaries_.freeze_capture && boundaries_.capture_lifetime_permits;
    }

    // The drawn view can be frozen now (true when no condition is drawn, and for a session whose capture is not connected).
    bool CaptureReady(const WpdAgentV2StatePayload& state, const WpdAgentV3Placement& placement, bool live) {
        const bool composite_ready = placement.source == WpdAgentV3PlacementSource::None ||
            state.composite.status != WpdAgentV2CompositeStatus::Unavailable;
        return composite_ready && (!CaptureConnected() || (live && boundaries_.capture_lifetime_permits() &&
            boundaries_.capture_ready(stage2_)));
    }

    std::optional<Code> CaptureRefusal(const WpdAgentV2StatePayload& state, const CameraHolds& holds, std::uint32_t serial,
        const WpdAgentV3Placement& placement) {
        if (capture_) return Code::CaptureRunning;
        const bool live = !capture_close_unconfirmed_ && Live(state);
        const bool connected = CaptureConnected();
        const bool ready = CaptureReady(state, placement, live);
        const bool checked_settings = holds.holds_readable && holds.holds.empty() && live && ready;
        const auto refusal = WpdAgentV3CapturePairRefusal({false, !holds.holds_readable, !holds.holds.empty(),
            live, ready, checked_settings && SettingsWriteBlocked(), placement.serial == serial});
        return refusal || connected ? refusal : std::optional{Code::CompositeNotReady};
    }

    bool CanStopCapture() const {
        return capture_ && !capture_->control->stop_requested.load() &&
            capture_->control->stage.load() != WpdAgentV3CaptureStatus::Composing;
    }

    static WpdAgentStillCaptureCompletion StopCompletion(const record_store::RunId& id) {
        WpdAgentStillCaptureCompletion completion;
        completion.result.run_id = id.Str();
        completion.result.choices = {WpdAgentV3Choice::Retake};
        for (auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::StoppedBeforeCapture))
            completion.result.rows.push_back({std::string(row.kind), std::move(row.text)});
        return completion;
    }

    // `purpose` pair freezes through freeze_capture, a calibration shot through freeze_calibration_capture; every other line is the same.
    std::optional<Code> BeginCapture(const std::vector<std::string>& aliases, const std::string& digest, std::uint32_t serial,
        WpdAgentCapturePurpose purpose = WpdAgentCapturePurpose::pair) {
        const auto id = record_store::RunId::Check(record_store::NewRunId());
        if (!id || digest.empty()) return Code::CompositeNotReady;
        const auto deadline = WpdAgentStillClock::now() + std::chrono::seconds{180};
        auto job = purpose == WpdAgentCapturePurpose::pair
            ? boundaries_.freeze_capture(stage2_, *id, aliases, digest, deadline, serial)
            : boundaries_.freeze_calibration_capture(stage2_, *id, aliases, digest, deadline, serial, purpose);
        if (!job || !job->run || !job->finish) return Code::CompositeNotReady;
        capture_.emplace(ActiveCapture{*id, deadline, WpdAgentStillClock::now() + kWpdAgentStillCloseBudget, std::move(*job)});
        capture_->purpose = purpose;
        WpdAgentV2Request stop;
        stop.operation = WpdAgentV2Operation::Press;
        stop.press = WpdAgentV2Press::StopLive;
        try {
            if (boundaries_.request_capture_stop) {
                if (boundaries_.request_capture_stop(stage2_)) return std::nullopt;
            } else if (stage2_.Press(stop)) {
                return std::nullopt;
            }
        } catch (...) {}
        FinishCapture(StopCompletion(*id), false);
        return std::nullopt;
    }

    WpdAgentCaptureCloseProgress CaptureClosed() {
        if (boundaries_.capture_closed) return boundaries_.capture_closed(stage2_);
        const auto state = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&state);
        if (!live || std::ranges::any_of(live->cameras, [](const auto& camera) {
                return camera.state == WpdAgentCameraState::Failed;
            })) return WpdAgentCaptureCloseProgress::Failed;
        return SessionsClosed(*live) ? WpdAgentCaptureCloseProgress::Closed : WpdAgentCaptureCloseProgress::Waiting;
    }

    void AdvanceCapture() {
        if (!capture_) return;
        auto& active = *capture_;
        if (active.worker.valid()) {
            if (active.worker.wait_for(std::chrono::seconds{0}) != std::future_status::ready) {
                if (active.control->stage.load() == WpdAgentV3CaptureStatus::Capturing &&
                    WpdAgentStillClock::now() >= active.deadline + kWpdAgentStillCloseBudget) {
                    active.control->ending.store(true);
                    capture_close_unconfirmed_ = true;
                    throw std::runtime_error("capture worker exceeded its shutdown budget");
                }
                return;
            }
            auto completion = StopCompletion(active.id);
            try { completion = active.worker.get(); } catch (...) {}
            FinishCapture(std::move(completion), true);
            return;
        }
        auto closed = WpdAgentCaptureCloseProgress::Failed;
        try { closed = CaptureClosed(); } catch (...) {}
        if (closed == WpdAgentCaptureCloseProgress::Waiting && WpdAgentStillClock::now() < active.live_close_deadline) return;
        if (closed != WpdAgentCaptureCloseProgress::Closed) {
            capture_close_unconfirmed_ = true;
            FinishCapture(StopCompletion(active.id), false);
            return;
        }
        if (active.control->stop_requested.load() || active.control->ending.load() || WpdAgentStillClock::now() >= active.deadline) {
            FinishCapture(StopCompletion(active.id), false);
            return;
        }
        try {
            auto frozen = active.job.run;
            auto control = active.control;
            control->stage.store(WpdAgentV3CaptureStatus::Capturing);
            active.worker = std::async(std::launch::async, [this, frozen=std::move(frozen), control=std::move(control)] {
                return frozen(holds_, *control);
            });
        } catch (...) {
            FinishCapture(StopCompletion(active.id), false);
        }
    }

    void FinishCapture(WpdAgentStillCaptureCompletion completion, bool permit_restart) {
        const auto id = capture_->id;
        const bool stopped = capture_->control->stop_requested.load() || capture_->control->ending.load();
        capture_close_unconfirmed_ = capture_close_unconfirmed_ || capture_->control->close_unconfirmed.load();
        if (completion.result.run_id != id.Str()) completion = StopCompletion(id);
        try { capture_->job.finish(completion); }
        catch (...) { permit_restart = false; }
        if (completion.settings) {
            const auto& settings = *completion.settings;
            try { ObservePreflightSettings(settings.digest, settings.bodies[0], settings.bodies[1]); }
            catch (...) { settings_ = {}; }
        }
        // The tilt against the mat is measured once for this pair, after the capture is over. A capture that was not complete and published
        // has no sources; nothing here reads the measurement back into the capture.
        if (!completion.mat_tilt_sources.empty() && boundaries_.measure_mat_tilt) {
            try { mat_tilt_.Queue(std::move(completion.mat_tilt_sources)); }
            catch (...) {}
        }
        const auto purpose = capture_->purpose;
        if (purpose != WpdAgentCapturePurpose::pair) {
            // A calibration shot: its end goes to the flow (TakeCalibrationShot), every end gives one, and a capture that ended without
            // saying how is a failed shot. Only a failed shot shows a result. Live is never started here: the flow says when.
            auto shot = std::move(completion.calibration);
            if (!shot || shot->purpose != purpose) {
                shot.emplace();
                shot->purpose = purpose;
                shot->end = WpdAgentCalibrationShotEnd::failed;
            }
            if (shot->end == WpdAgentCalibrationShotEnd::failed) {
                MakeCalibrationShotFailure(completion.result);
                capture_result_ = std::move(completion.result);
                result_purpose_ = purpose;
            } else {
                ClearCaptureResult();
            }
            calibration_shot_ = std::move(shot);
            capture_.reset();
            return;
        }
        capture_result_ = std::move(completion.result);
        result_purpose_ = WpdAgentCapturePurpose::pair;
        capture_.reset();
        if (!permit_restart || stopped || capture_close_unconfirmed_ || !completion.may_restart || !boundaries_.before_capture_restart) return;
        (void)RestartLiveAfterCapture();
    }

    // The one restart of Live after a capture: the holds are read again and must be readable and none, the host is told, one StartLive.
    // False when Live was not started. Never throws.
    bool RestartLiveAfterCapture() {
        try {
            const auto current = ReadCameraHolds(holds_, holds_location_, RegisteredAliases(), MapDigest());
            if (!current.holds_readable || !current.holds.empty()) return false;
            boundaries_.before_capture_restart();
            WpdAgentV2Request request;
            request.operation = WpdAgentV2Operation::Press;
            request.press = WpdAgentV2Press::StartLive;
            return stage2_.Press(request);
        } catch (...) {
            return false;
        }
    }

    static std::optional<Code> ApprovalAvailability(WpdAgentV3SettingsStatus status) {
        if (status == WpdAgentV3SettingsStatus::Mismatch) return Code::SettingsMismatch;
        if (status != WpdAgentV3SettingsStatus::NotApproved) return Code::NoSettingsToApprove;
        return std::nullopt;
    }

    std::optional<Code> Approve(std::uint32_t observed_serial, std::string_view digest) {
        if (settings_.serial != 0 && settings_.map_digest != digest) {
            settings_ = {};
            return Code::SettingsSerialChanged;
        }
        if (const auto refusal = ApprovalAvailability(settings_.status)) return refusal;
        if (settings_.serial != observed_serial) return Code::SettingsSerialChanged;
        record_store::WriteApprovedSettingsExclusive(boundaries_.root, settings_.record,
            std::chrono::steady_clock::now() + std::chrono::seconds{5});
        if (!MatchesApprovedRecord() || MapDigest() != digest)
            throw std::runtime_error("capture settings approval was not verified");
        settings_.status = WpdAgentV3SettingsStatus::Approved;
        return std::nullopt;
    }

    bool MatchesApprovedRecord() const {
        try {
            const auto bytes = record_store::ReadApprovedSettings(boundaries_.root);
            return bytes && *bytes == settings_.record;
        } catch (const record_store::RecordStoreError&) {
            return false;
        }
    }

    WpdAgentV3Settings Settings(std::string_view digest) {
        namespace session = wpd_agent_v3_session_detail;
        if (settings_.map_digest != digest) settings_ = {};
        if (settings_.status == WpdAgentV3SettingsStatus::Approved && !MatchesApprovedRecord())
            settings_.status = WpdAgentV3SettingsStatus::NotApproved;
        const auto described = capture_stage_text::DescribeSettings(
            static_cast<capture_stage_text::SettingsStatus>(settings_.status), settings_.summary, settings_.difference);
        if (!described) throw std::logic_error("capture settings have no display text");
        return {settings_.status, settings_.serial, session::Rows(described->rows), std::string(described->action),
            session::Confirm(described->confirm)};
    }

    std::uint32_t NewSettingsSerial() {
        std::uniform_int_distribution<std::uint32_t> range(1, kWpdAgentV3MaxCounter);
        for (;;) {
            const auto serial = range(random_);
            if (settings_serials_.insert(serial).second) return serial;
        }
    }

    // The tilt against the mat of a camera, for its level row. Display only.
    WpdAgentV3PhotoTilt PhotoTiltFor(const std::string& alias) {
        return wpd_agent_v3_session_detail::PhotoTiltOf(mat_tilt_.Snapshot(alias), MatTiltBoard::Clock::now());
    }

    // The steps of the tilt against the mat that the timer makes: the body saying near horizontal marks a value old (the stage 2 session
    // gives the newest level of each camera), and a waiting pair is measured once the host may let it start. Nothing is done without a
    // measuring from the boundaries.
    void AdvanceMatTilt() {
        if (!boundaries_.measure_mat_tilt) return;
        if constexpr (requires(Stage2Session& stage) { stage.NewestLevelSamples(); }) {
            for (const auto& [alias, level] : stage2_.NewestLevelSamples()) mat_tilt_.NoteBodyLevel(alias, level);
        }
        if (!mat_tilt_.waiting && !mat_tilt_.future.valid()) return;
        mat_tilt_.Advance(MatTiltMayStart(), boundaries_.measure_mat_tilt, boundaries_.mat_tilt_low_priority);
    }

    // The measurement of a pair does not start while a capture runs or its close is not confirmed, nor while a Live view is on its way up
    // or down: only when every camera runs, is stopped or failed (the originals are saved either way).
    bool MatTiltMayStart() {
        if (capture_ || capture_close_unconfirmed_) return false;
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live || live->cameras.empty()) return false;
        return std::ranges::all_of(live->cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Live || camera.state == WpdAgentCameraState::Stopped ||
                camera.state == WpdAgentCameraState::Failed;
        });
    }

    WpdAgentStage3Boundaries<Stage2Session> boundaries_;
    record_store::HoldsLocation holds_location_;
    Stage2Session stage2_;
    CameraHoldSession holds_;
    std::optional<ActiveCapture> capture_;
    std::optional<WpdAgentV3Result> capture_result_;
    bool capture_close_unconfirmed_{false};
    std::vector<CameraHold> visible_holds_;
    SettingsRead settings_;
    std::random_device random_;
    std::unordered_set<std::uint32_t> settings_serials_;
    MatTiltBoard mat_tilt_;
    std::optional<WpdAgentCalibrationShot> calibration_shot_;
    std::optional<WpdAgentCapturePurpose> result_purpose_;
};

} // namespace a0::phase0::experimental
