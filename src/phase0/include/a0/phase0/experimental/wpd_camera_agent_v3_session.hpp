#pragma once

// The dormant stage 3 session. The existing stage 2 session still owns Live View, its workers, and the drawing lanes.
#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/d810_capture_block_reader.hpp"
#include "a0/phase0/experimental/recording_destination_preparation.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/wpd_agent_rig_layout_press.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_settings_write.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_room.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_composite_overlap.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_one_camera.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_adjust.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_originals.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_result_preview.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_rig_layout.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <random>
#include <ranges>
#include <span>
#include <stop_token>
#include <thread>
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
    const auto& white_balance = D810SettingOf(D810SettingId::WhiteBalance);
    const auto& metering = D810SettingOf(D810SettingId::Metering);
    return {SettingNumber(values, 0x500fu), shutter / divisor, units_per_second / divisor,
        SettingNumber(values, 0x5007u), FormatD810Setting(white_balance, SettingNumber(values, white_balance.code)),
        FormatD810Setting(metering, SettingNumber(values, metering.code))};
}

inline std::vector<text::SettingDifference> SettingDifferences(
    const WpdAgentCaptureSettingsValues& first, const WpdAgentCaptureSettingsValues& second) {
    constexpr std::array differences{
        std::pair{0x500eu, text::SettingDifference::ExposureMode},
        std::pair{0xd054u, text::SettingDifference::IsoAuto},
        std::pair{0x500fu, text::SettingDifference::Iso},
        std::pair{0x500du, text::SettingDifference::ShutterSpeed},
        std::pair{0x5007u, text::SettingDifference::Aperture},
        std::pair{0x5005u, text::SettingDifference::WhiteBalance},
        std::pair{0x500bu, text::SettingDifference::Metering}};
    std::vector<text::SettingDifference> changed;
    for (const auto& [property, difference] : differences) {
        const auto index = static_cast<std::size_t>(FindProductCaptureProperty(property) - kProductCaptureProperties.data());
        if (first[index] != second[index]) changed.push_back(difference);
    }
    return changed;
}

inline std::string_view RefusalText(WpdAgentV3PressCode code) {
    const auto name = WpdAgentV3PressCodeName(code);
    const auto found = std::ranges::find(text::kPressRefusals, name, &text::Refusal::code);
    return found == text::kPressRefusals.end() ? std::string_view{} : found->text;
}

inline std::string PreparationResultText(const std::optional<RecordingDestinationPreparationResult>& result) {
    using Status = RecordingDestinationPreparationStatus;
    if (!result) return "未実施です。";
    switch (result->status) {
    case Status::PreparedCameraMemory: return "本体メモリーへ変更し、記録先を確認しました。";
    case Status::AlreadyCameraMemory: return "記録先はすでに本体メモリーです。";
    case Status::OpenFailed: return "登録済みカメラとの接続を確認できませんでした。";
    case Status::LiveStateReadFailed: return "ライブビューの状態を確認できませんでした。";
    case Status::LiveActive: return "ライブビューが動作中のため中止しました。";
    case Status::DestinationReadFailed: return "記録先を読み取れませんでした。";
    case Status::UnknownDestination: return "記録先の値を確認できませんでした。";
    case Status::WriteUnsupported: return "本体メモリーへ変更できることを確認できませんでした。";
    case Status::WriteUnconfirmed: return "記録先の変更結果を確認できませんでした。";
    case Status::ReadbackMismatch: return "変更後の記録先が本体メモリーと一致しませんでした。";
    case Status::CloseUnconfirmed: return "カメラとの接続が閉じたことを確認できませんでした。";
    case Status::InvalidBoundary:
    case Status::Retained:
    case Status::ReturnedToCard: return "準備の結果を確認できませんでした。";
    }
    return "準備の結果を確認できませんでした。";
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

// The pipe's placement from the machine's view (LivePlacementView): fixed-condition, manual, after-capture, and auto-start and auto-button
// (a position estimated from the Live View at the start of a session or by the button "自動調整", #437); none for no view. Every source the
// machine can say is said here: a source left as none would give serial 0, and a CapturePair that carries the serial of the picture on the
// screen would then be refused as seenSerialChanged for as long as that position stays. The serial is capped at kWpdAgentV3MaxCounter, and is
// 0 with none. A template of the view, so that this header does not read the headers of the live position (a host of a stage 2 session
// without a position machine never calls it).
template<class View>
[[nodiscard]] inline WpdAgentV3Placement PlacementOf(const std::optional<View>& view) {
    if (!view) return {};
    using Source = std::remove_cvref_t<decltype(view->source)>;
    WpdAgentV3Placement placement;
    switch (view->source) {
    case Source::fixed_condition: placement.source = WpdAgentV3PlacementSource::FixedCondition; break;
    case Source::manual: placement.source = WpdAgentV3PlacementSource::Manual; break;
    case Source::after_capture: placement.source = WpdAgentV3PlacementSource::AfterCapture; break;
    case Source::auto_start: placement.source = WpdAgentV3PlacementSource::AutoStart; break;
    case Source::auto_button: placement.source = WpdAgentV3PlacementSource::AutoButton; break;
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
// `turns` is the count the camera's picture is shown turned by now (#463): the direction (the arrow and its words) is the one seen on the
// turned picture; the value, its state, its times and whether it is old do not change. 0 gives the record as it is.
inline WpdAgentV3PhotoTilt PhotoTiltOf(const a0::m2::experimental::grid_sheet_tilt_display::MatTiltRecord& measured,
    a0::m2::experimental::grid_sheet_tilt_display::MatTiltClock::time_point now, a0::m2::experimental::QuarterTurns turns) {
    namespace display = a0::m2::experimental::grid_sheet_tilt_display;
    const display::MatTiltRecord record = display::TurnedMatTiltRecord(measured, turns);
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
// The record of a picture shown as it is stored (no turn).
inline WpdAgentV3PhotoTilt PhotoTiltOf(const a0::m2::experimental::grid_sheet_tilt_display::MatTiltRecord& record,
    a0::m2::experimental::grid_sheet_tilt_display::MatTiltClock::time_point now) {
    return PhotoTiltOf(record, now, a0::m2::experimental::QuarterTurns{});
}

// ---- The hand adjustment of the result (#445) ----

// The hand button of a direction of an AdjustResult step: the same as a StepPosition of the live view.
[[nodiscard]] inline LiveHandButton ResultHandButtonOf(WpdAgentV2Direction direction) {
    switch (direction) {
    case WpdAgentV2Direction::Left: return LiveHandButton::left;
    case WpdAgentV2Direction::Right: return LiveHandButton::right;
    case WpdAgentV2Direction::Up: return LiveHandButton::up;
    case WpdAgentV2Direction::Down: return LiveHandButton::down;
    case WpdAgentV2Direction::RotateCcw: return LiveHandButton::turn_counter_clockwise;
    case WpdAgentV2Direction::RotateCw: return LiveHandButton::turn_clockwise;
    }
    throw std::logic_error("unknown direction of a hand step");
}
[[nodiscard]] inline LiveHandStepSize ResultHandStepSizeOf(WpdAgentV2StepSize size) {
    switch (size) {
    case WpdAgentV2StepSize::Fine: return LiveHandStepSize::fine;
    case WpdAgentV2StepSize::Coarse: return LiveHandStepSize::coarse;
    case WpdAgentV2StepSize::Pixel: return LiveHandStepSize::pixel;
    }
    throw std::logic_error("unknown size of a hand step");
}

// What the check of a hand step on the result screen said, in the words of a refused live hand step (for StepRefusedText). `total` is the sum
// that was tried.
[[nodiscard]] inline LiveHandResult ResultHandRefusalOf(const LiveHandCheck& check, const a0::m2::experimental::HandCounts& total) {
    LiveHandResult result;
    result.total = total;
    switch (check.status) {
    case LiveHandCheck::Status::accepted: result.outcome = LiveHandOutcome::accepted; break;
    case LiveHandCheck::Status::refused_envelope:
        result.outcome = LiveHandOutcome::refused_envelope;
        result.exceeded = check.exceeded;
        break;
    case LiveHandCheck::Status::refused_cover:
        result.outcome = LiveHandOutcome::refused_cover;
        result.seam_covered = check.seam_covered;
        result.output_covered = check.output_covered;
        break;
    case LiveHandCheck::Status::refused_unsolvable: result.outcome = LiveHandOutcome::refused_unsolvable; break;
    case LiveHandCheck::Status::error:
        result.outcome = LiveHandOutcome::refused_error;
        result.detail = check.detail;
        break;
    }
    return result;
}

// The words of the result screen for how a remake ended (never saved).
[[nodiscard]] inline result_adjust_text::RemakeFailure RemakeFailureOf(WpdAgentRemakeEnd end) {
    switch (end) {
    case WpdAgentRemakeEnd::prior_changed: return result_adjust_text::RemakeFailure::prior_changed;
    case WpdAgentRemakeEnd::composite_unavailable: return result_adjust_text::RemakeFailure::composite_unavailable;
    case WpdAgentRemakeEnd::write_failed: return result_adjust_text::RemakeFailure::write_failed;
    case WpdAgentRemakeEnd::saved:
    case WpdAgentRemakeEnd::internal: return result_adjust_text::RemakeFailure::internal;
    }
    return result_adjust_text::RemakeFailure::internal;
}

// The rows that a capture adds after its composite is made (they are not in the result of a remake, which is made from the copy taken before
// them): a version remade from the saved photos carries them over from the version shown, so that a notice of the capture does not read as
// solved when the version changes.
// The row "uncalibratedLayout" (a composite made with a condition that was not calibrated for the placement, #304) is one of them: it is added
// after the composite too, and the version remade says it as the version shown does.
// The row "liveClosedCapture" (#426) is one of them as well: the photographs of a version remade are the ones that were taken with Live View
// stopped first, so the warning stays with them.
// The row "captureRoomLow" (#469) is not one of them: it speaks of the disk at the moment of the capture, not of the photographs.
[[nodiscard]] inline bool IsCarriedCaptureRowKind(std::string_view kind) noexcept {
    return kind == "calibrationMark" || kind == "holdNotice" || kind == "handNotice" || kind == "settingsWarning" ||
        kind == "uncalibratedLayout" || kind == capture_stage_text::kSettingsUnapprovedRowKind ||
        kind == capture_stage_text::kLiveClosedCaptureRowKind;
}

// #458: adds the row of the kind "settingsUnapproved" to the result of a pair capture whose shutters were sent while the approval record did
// not match. It goes right after the leading rows that the limit never drops (result, unconfirmed, revision, the calibration's rows), once.
// A full list gives up its last row that may be dropped, other than the notice of the hold (RowToGiveUp of wpd_camera_agent_v3_capture.hpp);
// when there is none, the row is not added.
inline void AddSettingsUnapprovedRow(WpdAgentV3Result& result) {
    const auto kind = capture_stage_text::kSettingsUnapprovedRowKind;
    if (std::ranges::any_of(result.rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; })) return;
    if (result.rows.size() >= kWpdAgentV3MaxRows) {
        const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(result.rows, false);
        if (!give_up) return;
        result.rows.erase(result.rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
    }
    auto row = capture_stage_text::DescribeSettingsUnapproved();
    const auto place = std::ranges::find_if(result.rows,
        [](const WpdAgentV3Row& other) { return !wpd_agent_still_capture_detail::IsKeptResultRowKind(other.kind); });
    result.rows.insert(place, WpdAgentV3Row{std::string(row.kind), std::move(row.text)});
}

// #469: adds the warning of the room on the disk as the last row, in the way of the left/right warning: only when the list has room for it, so
// that no other row is ever dropped for it. Nothing is added while there is enough room or nothing is known.
inline void AddCaptureRoomRow(std::vector<WpdAgentV3Row>& rows, const CaptureRoomSeen& seen) {
    if (seen.room != CaptureRoom::low && seen.room != CaptureRoom::full) return;
    if (rows.size() >= kWpdAgentV3MaxRows) return;
    auto row = capture_stage_text::DescribeCaptureRoomLow(seen.pairs_left);
    rows.push_back({std::string(row.kind), std::move(row.text)});
}

// #426: the row of the kind "liveClosedCapture", for a capture that handed a shutter over with Live View stopped and closed first although
// this Agent borrows the open Live View sessions for a capture (the focus may have moved at the stop). The sentence names the press of a pair
// capture; a calibration shot and a one-camera capture get it through the adapters that say that press their own way.
[[nodiscard]] inline WpdAgentV3Row LiveClosedCaptureRow(WpdAgentCapturePurpose purpose) {
    auto described = capture_stage_text::DescribeLiveClosedCapture();
    std::vector<WpdAgentV3Row> rows;
    rows.push_back({std::string(described.kind), std::move(described.text)});
    if (IsCalibrationCapture(purpose)) capture_stage_text::AdaptRowsToCalibrationShotDraft(rows);
    else if (IsOneCameraCapture(purpose)) capture_stage_text::AdaptRowsToOneCameraShotDraft(rows);
    return std::move(rows.front());
}

// Adds that row to the result of a pair capture or of a one-camera capture, once, in the way of AddSettingsUnapprovedRow: right after the
// leading rows that the limit never drops, and a full list gives up its last row that may be dropped, other than the notice of the hold
// (RowToGiveUp); when there is none, the row is not added.
inline void AddLiveClosedCaptureRow(WpdAgentV3Result& result, WpdAgentCapturePurpose purpose) {
    const auto kind = capture_stage_text::kLiveClosedCaptureRowKind;
    if (std::ranges::any_of(result.rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; })) return;
    auto row = LiveClosedCaptureRow(purpose);
    if (result.rows.size() >= kWpdAgentV3MaxRows) {
        const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(result.rows, false);
        if (!give_up) return;
        result.rows.erase(result.rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
    }
    const auto place = std::ranges::find_if(result.rows,
        [](const WpdAgentV3Row& other) { return !wpd_agent_still_capture_detail::IsKeptResultRowKind(other.kind); });
    result.rows.insert(place, std::move(row));
}

// Carries the rows of the kinds above from the version shown to the version remade, in their order. calibrationMark goes right after the row
// of the version (the row of the version stays right after the unconfirmed row) and settingsUnapproved right after the leading rows that are
// never dropped; the others go at the end while there is room. A row of the same kind and text that the remade result already has is not
// added again. A full list gives up its last row that may be dropped for calibrationMark and settingsUnapproved. The rows of the remade
// result are changed only when all of them could be carried (a throw leaves them as they were). The text of a row is not changed.
//
// The notice of a hold is never the row that is left out (#304), as AppendHoldNotice keeps it on the version shown: a row of the others takes
// no place that the notice still needs, and the notice itself takes the place of the last row that may be dropped when the list is already
// full, a row of a kept kind when every row is of one (the same choice as AppendHoldNotice: RowToGiveUp with `may_take_kept`).
// The row "uncalibratedLayout" is a warning, so it is carried as the marks are: when the list has no room for it and the notice that still
// waits, rows that may be dropped give way (the newest first, RowToGiveUp), and it is left out only when they cannot make the room.
// The count (the rows a version remade holds, each a fixed count of AddComposite): the result 1, unconfirmed 1, revision 1, the registration
// lines 7 at most, tolerance 1, the notes 3 at most: 14. A pair capture leaves nothing before its composite (Compose is given the rows of an
// empty result), so a version remade holds 14 rows at most before the rows below; the calibrationMark (a calibration's composite) and
// settingsUnapproved (any other pair capture, FinishCapture) never come together, so 15 at most with the mark, and the notice makes 16 = the
// limit. With the row "uncalibratedLayout" that is 17, so the newest of the version's own notes gives way to it. A placement that is
// calibrated has no such row, and nothing is dropped.
// The row "liveClosedCapture" (#426) is carried as settingsUnapproved is, to the same place and with the same room made for it. It stands
// only after a capture that could not borrow the Live View sessions, and then it is one row more in the counts above.
inline void CarryCaptureRows(const WpdAgentV3Result& shown, WpdAgentV3Result& remade) {
    auto rows = remade.rows;
    const auto has = [&rows](const WpdAgentV3Row& row) {
        return std::ranges::any_of(rows, [&row](const WpdAgentV3Row& other) { return other.kind == row.kind && other.text == row.text; });
    };
    std::vector<WpdAgentV3Row> marks;
    std::vector<WpdAgentV3Row> others;
    for (const auto& row : shown.rows) {
        if (!IsCarriedCaptureRowKind(row.kind)) continue;
        const bool mark = row.kind == "calibrationMark" || row.kind == capture_stage_text::kSettingsUnapprovedRowKind ||
            row.kind == capture_stage_text::kLiveClosedCaptureRowKind;
        (mark ? marks : others).push_back(row);
    }
    for (auto& mark : marks) {
        if (has(mark)) continue;
        if (rows.size() >= kWpdAgentV3MaxRows) {
            const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(rows, false);
            if (!give_up) continue;
            rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
        }
        if (mark.kind == capture_stage_text::kSettingsUnapprovedRowKind ||
            mark.kind == capture_stage_text::kLiveClosedCaptureRowKind) {
            const auto place = std::ranges::find_if(rows,
                [](const WpdAgentV3Row& row) { return !wpd_agent_still_capture_detail::IsKeptResultRowKind(row.kind); });
            rows.insert(place, std::move(mark));
            continue;
        }
        const auto after = [&rows](std::string_view kind) {
            return std::ranges::find_if(rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; });
        };
        auto place = after("revision");
        if (place == rows.end()) place = after("unconfirmed");
        if (place == rows.end()) place = after("result");
        rows.insert(place == rows.end() ? rows.begin() : std::next(place), std::move(mark));
    }
    bool notice_waits = std::ranges::any_of(others, [&has](const WpdAgentV3Row& row) { return row.kind == "holdNotice" && !has(row); });
    for (auto& row : others) {
        if (has(row)) continue;
        if (row.kind == "holdNotice") {
            notice_waits = false;
            if (rows.size() >= kWpdAgentV3MaxRows) {
                const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(rows, true);
                if (!give_up) continue;
                rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
            }
        } else if (row.kind == "uncalibratedLayout") {
            // Made on a copy: when the rows that may be dropped cannot make the room, the list is left as it was.
            auto trial = rows;
            const std::size_t waiting = notice_waits ? 1U : 0U;
            bool room = true;
            while (trial.size() + waiting >= kWpdAgentV3MaxRows) {
                const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(trial, false);
                if (!give_up) {
                    room = false;
                    break;
                }
                trial.erase(trial.begin() + static_cast<std::ptrdiff_t>(*give_up));
            }
            if (!room) continue;
            rows = std::move(trial);
        } else if (rows.size() + (notice_waits ? 1U : 0U) >= kWpdAgentV3MaxRows) {
            continue;
        }
        rows.push_back(std::move(row));
    }
    remade.rows = std::move(rows);
}
} // namespace wpd_agent_v3_session_detail

// What the move of the AF frame (#351, #426) came to for one MoveAfArea press, as the camera's own part says it (the AF parts are read by
// the build with that move only, and this header sees none of their types). Reserved: one move is reserved and the camera's worker runs it
// between two frames. NotSent: the click was taken and answered, nothing is reserved and nothing will be sent; the sentence is on the
// camera's row of the next answer to afArea. Refused: the click cannot be taken.
enum class WpdAgentAfAreaPress { Reserved, NotSent, Refused };

template<class Stage2Session>
struct WpdAgentStage3Boundaries {
    record_store::TrustedRecordRoot root;
    // The digest of the current registered identity map, from the trusted registration reader.
    std::function<std::string()> registration_map_digest;
    std::function<D810CaptureHoldDecision()> settings_write_hold{wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold};
    // Future wiring calls the locked position runtime and gives stale presses the same hand notice as Stage 2.
    std::function<bool(Stage2Session&, std::uint32_t)> return_to_automatic;
    // The button "自動調整" (#437), installed together by the host. `auto_adjust_available`: an estimate from the Live View can be asked for
    // now (the entrance of the estimate was given and the condition that was read has registration.live). `auto_adjust`: the press, with the
    // serial of the picture the person saw; true when it was taken (what it came to is said in the band's rows, in the development preview's
    // words). Either empty: the press is refused with autoAdjustUnavailable. Nothing is sent to a body: the estimate reads the frames the
    // cameras already hold.
    std::function<bool(Stage2Session&)> auto_adjust_available;
    std::function<bool(Stage2Session&, std::uint32_t)> auto_adjust;
    std::function<bool(Stage2Session&)> capture_ready;
    std::function<bool()> capture_lifetime_permits;
    std::function<std::optional<WpdAgentStillCaptureJob>(Stage2Session&, const record_store::RunId&,
        const std::vector<std::string>&, std::string_view, WpdAgentStillClock::time_point, std::uint32_t)> freeze_capture;
    std::function<void()> before_capture_restart;
    std::function<bool(Stage2Session&)> request_capture_stop;
    std::function<WpdAgentCaptureCloseProgress(Stage2Session&)> capture_closed;
    std::function<void(std::string_view)> capture_log;
    // The tilt against the mat (display only; nothing that decides reads it). Empty `measure_mat_tilt`: nothing is measured and every
    // photoTilt is none. The measuring reads one verified original and measures it; the step runs the measuring at the priority the host
    // wants (empty: as it is); the log takes one line of numbers and codes.
    MatTiltMeasureOne measure_mat_tilt;
    MatTiltLowPriority mat_tilt_low_priority;
    std::function<void(const std::string&)> mat_tilt_log;
    // Installed together by the host. The real camera has no focus entrance until its send path is reviewed.
    // Reservation and capture admission are serialized by the session host; reservation must also recheck
    // the target worker's frame transfer, readiness and outstanding operation under its lock.
    std::function<WpdAgentV3FocusRow(Stage2Session&, const std::string&)> focus_view;
    std::function<bool(Stage2Session&, const std::string&, WpdAgentV3Press)> reserve_focus;
    std::function<bool(Stage2Session&)> focus_busy;
    // Empty in the standard Agent. An injected worker owns its connections until
    // it returns. It rechecks registration and holds before touching either body,
    // and stops new work on the supplied stop signal or deadline.
    std::function<RecordingDestinationPreparationPairResult(
        std::string_view, std::stop_token, WpdAgentStillClock::time_point)> prepare_recording_destination;
    // Empty in the standard Agent (no cameraSettings operation, no CameraSettings press). In the dedicated build the settings screen of the
    // development preview, behind the functions of its boundary. Called under the host lock only, by one thread at a time.
    WpdAgentSettingsWriteBoundary settings_write;
    // Empty in the standard Agent (no calibration operation, no Recalibration press, and the session never reads the calibration's state). In
    // the dedicated build (A0_BUILD_WPD_CAMERA_AGENT_RECALIBRATION) the desk of the one-button recalibration behind the functions of its
    // boundary. Called under the host lock only, by one thread at a time.
    WpdAgentRecalibrationBoundary recalibration;
    // The freezing of a calibration shot: the same frozen view and job as freeze_capture, with the purpose of the shot. Called only while
    // `recalibration` is supported. Empty: a calibration shot is refused (compositeNotReady) and nothing is begun.
    std::function<std::optional<WpdAgentStillCaptureJob>(Stage2Session&, const record_store::RunId&, const std::vector<std::string>&,
        std::string_view, WpdAgentStillClock::time_point, std::uint32_t, WpdAgentCapturePurpose)> freeze_calibration_capture;
    // The freezing of a one-camera capture (#351): the same job as freeze_capture for one body (0 is CAM-A, 1 is CAM-B). It does not stop the
    // live position machine and reads neither a drawn view nor a grant. Empty in an Agent that does not offer the capture of one camera: the
    // operation oneCameraCapture and the press CaptureOne are then not offered either.
    std::function<std::optional<WpdAgentStillCaptureJob>(Stage2Session&, const record_store::RunId&, const std::vector<std::string>&,
        std::string_view, WpdAgentStillClock::time_point, std::uint32_t, int)> freeze_one_camera;
    // Whether the freezing of a one-camera capture can begin now: the two bodies show fresh frames. It does not ask for a drawn composite,
    // which a one-camera capture does not make (`capture_ready` does, for a pair capture). Empty: the one-camera capture asks
    // `capture_ready`, as a pair capture does.
    std::function<bool(Stage2Session&)> capture_ready_one_camera;
    // The move of the AF frame (#351, #426), installed together by the host, together with the focus entrance above: the AF row of a camera
    // is read through the focus turn of that camera. Both empty in an Agent that does not offer it: the operation afArea and the press
    // MoveAfArea are then not offered either, and nothing of this Agent changes. The answer is the whole answer to afArea, made by the
    // entrance from the sentences of the shared AF parts (request id, the registered aliases in the order of hello, and the reason that the
    // session gives every camera when the press cannot be taken for a reason that is not the camera's: empty when there is none). The press
    // takes the alias of the camera that was clicked, the frame number and the picture size of the click and the clicked pixel of that
    // picture (the camera reads them with the newest header it holds); the session judged the capture, the calibration, the settings
    // screen and Live before it comes here.
    std::function<std::string(Stage2Session&, std::string_view, const std::vector<std::string>&, const std::string&)> af_area_answer;
    std::function<WpdAgentAfAreaPress(Stage2Session&, const std::string&, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
        std::uint32_t)> af_area_press;
    // The move of both AF frames from one point of the merged picture (#442), installed after the move of the AF frame above (it needs both of
    // that move's entrances). The two are empty in an Agent that does not offer them: the operation afAreaJoined and the press MoveAfAreaJoined
    // are then not offered either.
    //   af_area_joined_answer: the whole answer to afAreaJoined (as af_area_answer: request id, the aliases in the order of hello, the reason
    //     that holds every camera back, or empty).
    //   af_area_joined_press: the aliases in the order of hello, the number of the picture that was clicked, its placement serial, its size and
    //     the clicked pixel. The Agent checks the serial and the size against the picture it shows, and the pixel against that picture.
    std::function<std::string(Stage2Session&, std::string_view, const std::vector<std::string>&, const std::string&)> af_area_joined_answer;
    std::function<WpdAgentAfAreaPress(Stage2Session&, const std::vector<std::string>&, std::uint32_t, std::uint64_t, std::uint32_t,
        std::uint32_t, std::uint32_t, std::uint32_t)> af_area_joined_press;
    // The marks of the AF frames of the cameras (#442), installed with the move of the AF frame above (it reads what that move's entrance
    // reads). Empty in an Agent that does not offer it: the operation afAreaMarks is then not offered either. The whole answer to
    // afAreaMarks: request id and the aliases in the order of hello. It reads the headers that the cameras already hold and sends nothing,
    // so the session gives it no reason that holds the cameras back.
    std::function<std::string(Stage2Session&, std::string_view, const std::vector<std::string>&)> af_area_marks_answer;
    // The check of a hand step on the result screen (#445), made from the condition that the capture composed with: the checks of a live hand
    // step, through a cover gate of its own (not the live view's). Empty in an Agent that does not offer the hand adjustment of the result:
    // the operation resultAdjust and the press AdjustResult are then not offered either. Nothing here reads or sends to a camera.
    std::function<LiveHandChecker(const a0::m2::experimental::LoadedFixedCompositeConditionV3&)> result_hand_checker;
    // The JPEG of a crop of the preview of a remake (#446): the encoder of the live composite picture (BGRA in, the bytes of a JPEG out,
    // empty when there is none). Empty, or no result_hand_checker: the operation resultPreview is not offered. Called by a worker of the
    // session; nothing here reads or sends to a camera.
    std::function<std::vector<std::uint8_t>(const WpdAgentPreviewCropPixels&)> result_preview_encoder;
    // Live View is kept stopped while a result is on the screen (#449). True only in the operator app's Agent (wpd_agent_product_still.hpp).
    // With it, a capture whose result is shown and a recalibration composite shown as a result do not start Live View when they end: the one
    // start that they would send is kept (live_owed_run_) and sent once, when a person puts that result away with the press DismissResult
    // or opens the recalibration from it. With it false the session behaves exactly as before, the press DismissResult is not offered, and
    // nothing is kept.
    bool hold_live_for_result{false};
    // The clock of the Agent for the seconds of the row "liveStarting" (#453). Empty: WpdAgentStillClock::now(). A test gives its own.
    std::function<WpdAgentStillClock::time_point()> clock;
    // The capture that borrows the open Live View sessions (#426, ADR-0044). All four empty, as in an Agent built without it: a capture
    // stops and closes Live View first, exactly as before. Installed (InstallWpdAgentLiveOpenCapture of wpd_agent_product_still.hpp),
    // together with capture_closed: a capture asks the Live View workers to pause between two frames, borrows their open sessions for its
    // camera transaction (the job's take_loan) and stops and closes Live View only afterwards, so that nothing ends Live View between the
    // press and the shutter. When the sessions cannot be borrowed, the same press is taken the way of before, and its result says so.
    //   capture_hold_begin   asks the workers to pause; false: not possible now
    //   capture_hold_cancel  ends a hold that was asked or answered, by the stop and close of before (capture_closed is polled after it)
    //   capture_loan_end     ends the loan after the camera transaction the same way (capture_closed is polled after it); the answer
    //                        says whether Live View went on without a close, which the session does not use
    //   capture_loan_abort   ends a hold or a loan by the stop of Live View at once, when the capture cannot go on; nothing is polled
    std::function<bool(Stage2Session&)> capture_hold_begin;
    std::function<void(Stage2Session&)> capture_hold_cancel;
    std::function<bool(Stage2Session&, bool)> capture_loan_end;
    std::function<void(Stage2Session&)> capture_loan_abort;
    // The free bytes of the disk that holds the capture records (#469); empty optional: it cannot be told. Read when a capture is pressed,
    // before anything is changed, and for the state at most once in kCaptureRoomViewAge. Empty function: nothing is asked and nothing is said.
    std::function<std::optional<std::uint64_t>()> capture_room;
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

    // The optional compositeOverlap operation (#454): offered when the stage 2 session keeps the overlap of the picture it shows
    // (ShownCompositeOverlap). A stage 2 session without it (a test double, or a build without the joined picture) does not offer it, and an Agent
    // built on one refuses the operation as one it does not know. The answer only copies the rows that the picture was drawn with: it
    // measures nothing, changes nothing in the session and sends nothing to a camera. It is refused with CompositeFrameUnavailable when no
    // picture is shown, the picture shown has no rows, or a row breaks the rules of the answer, and with CompositeFrameTooLarge for a picture
    // that compositeFrame would refuse for its size.
    static constexpr bool kStage2OffersCompositeOverlap = requires(Stage2Session& stage) { stage.ShownCompositeOverlap(); };
    bool SupportsCompositeOverlap() const noexcept { return kStage2OffersCompositeOverlap; }
    WpdAgentV2Answer<WpdAgentV3CompositeOverlap> CompositeOverlap() {
        if constexpr (kStage2OffersCompositeOverlap) {
            const auto shown = stage2_.ShownCompositeOverlap();
            if (!shown || !shown->rows) return WpdAgentV2Rejection::CompositeFrameUnavailable;
            if (shown->width > kWpdAgentV2MaxCompositeFrameDimension || shown->height > kWpdAgentV2MaxCompositeFrameDimension) {
                return WpdAgentV2Rejection::CompositeFrameTooLarge;
            }
            WpdAgentV3CompositeOverlap answer;
            answer.frame_number = shown->frame_number;
            answer.placement_serial = shown->placement_serial;
            answer.width = shown->width;
            answer.height = shown->height;
            answer.seam_column = shown->seam_column;
            answer.first.reserve(shown->rows->size());
            answer.end.reserve(shown->rows->size());
            for (const auto& row : *shown->rows) {
                answer.first.push_back(row.first);
                answer.end.push_back(row.end);
            }
            if (CheckWpdAgentV3CompositeOverlap(answer) != nullptr) return WpdAgentV2Rejection::CompositeFrameUnavailable;
            return answer;
        } else {
            return WpdAgentV2Rejection::UnsupportedOperation;
        }
    }
    void Tick() {
        stage2_.Tick();
        // A focus press that ended gives the estimate its frames again (HoldEstimateForFocus).
        if (FocusConnected()) HoldEstimateForFocus(boundaries_.focus_busy(stage2_));
        AdvanceCapture();
        AdvanceResultAdjust();
        AdvanceResultPreview();
        AdvancePreparation();
        AdvanceSettingsWrite();
        AdvanceMatTilt();
        AdvanceCalibration();
    }
    void RequestStop() {
        // The start of Live View that was kept for the result on the screen is never sent once the Agent stops (#449).
        DropLiveOwed("stopping");
        settings_stopping_ = true;
        // The preview of a remake starts nothing more and lets the saved photos go (a running job ends on its own and is waited for).
        preview_stopping_ = true;
        ReleaseResultPreview();
        if (capture_) capture_->control->ending.store(true);
        if (preparation_worker_.valid()) preparation_stop_.request_stop();
        if (boundaries_.settings_write.supported()) boundaries_.settings_write.stop();
        if (CalibrationConnected()) boundaries_.recalibration.stop();
        stage2_.RequestStop();
    }
    void StopAndClose() {
        DropLiveOwed("stopping");
        // The calibration's worker is asked to stop first and waited for last: it reads saved files and writes through its sinks and never
        // uses a camera, so a long job must not delay the close of the cameras.
        if (CalibrationConnected()) boundaries_.recalibration.stop();
        if (capture_) {
            capture_->control->ending.store(true);
            LogWpdCapture(boundaries_.capture_log, {{"stage", "shutdown"}, {"outcome", "stopping"}});
            // #426: a hold or a loan of the Live View sessions that is still open is ended by the stop of Live View before the worker is
            // waited for. A worker that had ended while the close after its loan was waited for keeps the completion it made.
            AbortOpenCaptureHold(*capture_);
            auto completion = capture_->finished ? std::move(*capture_->finished) : StopCompletion(capture_->id);
            capture_->finished.reset();
            if (capture_->worker.valid()) {
                // Only a worker that was already found late is not waited for again. A close of the cameras that was not confirmed
                // says nothing about the worker (#426: after a loan it may still compose), so it keeps the whole budget.
                const auto wait = capture_worker_overdue_ ? std::chrono::seconds{0} : kWpdAgentStillCloseBudget;
                if (capture_->worker.wait_for(wait) != std::future_status::ready) {
                    // The host exits retaining its process lease. The future
                    // and its session stay alive until that exit.
                    capture_close_unconfirmed_ = true;
                    capture_worker_overdue_ = true;
                    LogWpdCapture(boundaries_.capture_log, {{"stage", "shutdown"}, {"outcome", "timeout"}});
                    // #426: a worker that borrowed the sessions and gave them back still runs (it composes): the cameras are asked
                    // to stop and close before the host is told, so that no body is left in Live View.
                    if (capture_->lent && capture_->control->transaction_ended.load()) CloseLiveAfterLoanTimeout();
                    throw std::runtime_error("capture worker did not close");
                }
                try { completion = capture_->worker.get(); }
                catch (...) { LogWpdCapture(boundaries_.capture_log, {{"stage", "worker"}, {"outcome", "failed"}}); }
            }
            FinishCapture(std::move(completion), false);
        }
        if (preparation_worker_.valid()) {
            preparation_stop_.request_stop();
            const auto wait = preparation_close_unconfirmed_ ? std::chrono::seconds{0} : kWpdAgentStillCloseBudget;
            if (preparation_worker_.wait_for(wait) != std::future_status::ready) {
                preparation_close_unconfirmed_ = true;
                throw std::runtime_error("recording destination worker did not close");
            }
            FinishPreparation();
        }
        if (boundaries_.settings_write.supported()) {
            // A read or a write of the settings screen ends by its own stop and closes its camera: the longest write, the watchdog's
            // limit and the close budget. Not ended, or a camera not confirmed closed: the host ends the process keeping its lease.
            settings_stopping_ = true;
            boundaries_.settings_write.stop();
            if (!boundaries_.settings_write.wait_closed(kSettingsWriteCloseWait)) {
                settings_close_unconfirmed_ = true;
                throw std::runtime_error("settings write worker did not close");
            }
        }
        stage2_.StopAndClose();
        if (capture_close_unconfirmed_) throw std::runtime_error("capture session close was not confirmed");
        if (preparation_close_unconfirmed_) throw std::runtime_error("recording destination session close was not confirmed");
        if (settings_close_unconfirmed_) throw std::runtime_error("settings write session close was not confirmed");
        // The cameras are closed and confirmed before the measuring is waited for: the measuring only reads a saved original and never
        // uses a camera or stage 2, so a long measuring must not delay the close of the cameras or the count of their close budget.
        // When the close was not confirmed, the host ends the process without running destructors and the wait is not made.
        mat_tilt_.Wait();
        if (CalibrationConnected()) boundaries_.recalibration.wait();
        // The check of a hand step on the result screen and the remake of the result's composite read saved files and write the version's
        // folder only, and never use a camera: they are waited for after the cameras are closed, with no budget of a camera (#445).
        if (adjust_check_ && adjust_check_->worker.valid()) adjust_check_->worker.wait();
        if (remake_ && remake_->worker.valid()) remake_->worker.wait();
        // The keep of a position as the calibration (#471) reads and writes the settings folder only: waited for the same way.
        if (keep_ && keep_->worker.valid()) keep_->worker.wait();
        // The load and the drawing of the preview of a remake (#446) read the saved photos only and write nothing: waited for the same way.
        preview_stopping_ = true;
        if (preview_job_ && preview_job_->worker.valid()) preview_job_->worker.wait();
        ReleaseResultPreview();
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
        const auto say = CaptureSayOf(*live, holds, state.placement, CaptureKind::pair);
        const auto capture = say.refusal;
        std::string capture_reason = say.reason;
        // The calibration holds the cameras' place (it composes, computes, waits for a decision or writes): every press but StopLive is
        // refused with the calibration's sentence, and so is a capture (R0 §3.3). Never while a capture runs: that branch says it.
        const auto calibration_hold = capture_ ? std::optional<WpdAgentRecalibrationRefusal>{} : CalibrationHoldRefusal(holds);
        if (calibration_hold) {
            state.capture.allowed = {false, std::optional<Code>{calibration_hold->code}, calibration_hold->sentence};
        } else {
            state.capture.allowed = {!capture, capture, std::string(capture_reason)};
        }
        bool result_shown = false;
        if (capture_) {
            state.capture.status = capture_->control->stage.load();
            // #426: while the Live View workers are asked to pause for a capture that borrows their sessions, nothing is stopped, and the
            // row says that instead of the stop (the status is the same). A worker that has ended while the stop and close after its loan
            // is still waited for says the stop.
            const auto progress = capture_->finished ? text::Progress::StoppingLive
                : state.capture.status == WpdAgentV3CaptureStatus::StoppingLive
                ? (capture_->holding ? text::Progress::HoldingLive : text::Progress::StoppingLive)
                : state.capture.status == WpdAgentV3CaptureStatus::Composing
                ? text::Progress::Composing : IsOneCameraCapture(capture_->purpose)
                ? text::Progress::CapturingOne : text::Progress::Capturing;
            auto row = text::DescribeProgress(progress);
            state.capture.rows.push_back({std::string(row.kind), std::move(row.text)});
        } else if (calibration_hold && boundaries_.recalibration.composing()) {
            // The desk composes the drawing's pair: the capture says so, as a pair capture does while it composes (R0 decision 3). The holds
            // are not listed meanwhile, as while a capture runs.
            state.capture.status = WpdAgentV3CaptureStatus::Composing;
            auto row = text::DescribeProgress(text::Progress::Composing);
            state.capture.rows.push_back({std::string(row.kind), std::move(row.text)});
            state.holds.clear();
        } else if (capture_result_) {
            result_shown = true;
            state.capture.status = WpdAgentV3CaptureStatus::Ended;
            state.capture.result = capture_result_;
            // The row of the kept start of Live View (#449) is only in this copy: capture_result_ itself, the records and the fixtures that
            // compare it stay as they are. It is the last row, only while the start is owed for this very result and only when the rows
            // have room: no other row (a warning among them) is ever dropped for it.
            if (live_owed_run_ && *live_owed_run_ == capture_result_->run_id &&
                state.capture.result->rows.size() < kWpdAgentV3MaxRows) {
                state.capture.result->rows.push_back(
                    {std::string(text::kLiveHeldRowKind), std::string(text::kLiveHeldRowText)});
            }
        }
        const auto warning = std::ranges::find_if(state.settings.rows, [](const WpdAgentV3Row& row) {
            return row.kind == "settingsWarning";
        });
        if (warning != state.settings.rows.end()) state.capture.rows.push_back(*warning);
        const auto add = [&](WpdAgentV3Press press, std::optional<WpdAgentV3PressCode> code) {
            state.presses.push_back({press, !code, code ? std::string(RefusalText(*code)) : std::string{}});
        };
        // The presses that need both cameras (ReturnToAutomatic, AutoAdjust): in a session that runs on one camera a Live that does not run
        // says the sentence of that case; every other code, and a session of two cameras, says what `add` says (#460).
        const bool one_camera_running = OneCameraRunning(*live);
        const auto add_pair_only = [&](WpdAgentV3Press press, std::optional<WpdAgentV3PressCode> code) {
            state.presses.push_back({press, !code, code ? PairOnlyReason(*code, one_camera_running) : std::string{}});
        };
        if (PreparationBlocksControls()) {
            for (const auto press : kWpdAgentV3Presses) {
                if (press == WpdAgentV3Press::CapturePair) {
                    state.presses.push_back({press, false, std::string(capture_reason)});
                } else {
                    state.presses.push_back({press, false, std::string(PreparationControlReason())});
                }
            }
        } else if (capture_) {
            for (const auto press : kWpdAgentV3Presses) {
                if (press == WpdAgentV3Press::CapturePair) {
                    state.presses.push_back({press, !capture, std::string(capture_reason)});
                } else add(press, press != WpdAgentV3Press::StopLive ? std::optional{Code::CaptureRunning} :
                    CanStopCapture() ? std::nullopt : std::optional{Code::LiveNotRunning});
            }
        } else if (RemakeRunning()) {
            // The result's composite is made again from the saved photos (#445). No camera is used, so Live, the hand steps of the live view
            // and ReturnToAutomatic keep their own rows; the capture row says the capture's refusal (CaptureRefusal: the holds first); every
            // other row, the focus and AutoAdjust ones too, waits for the remake.
            const auto remaking = result_adjust_text::RemakingReasonText();
            for (const auto press : kWpdAgentV3Presses) {
                if (press == WpdAgentV3Press::CapturePair) {
                    state.presses.push_back({press, !capture, std::string(capture_reason)});
                } else if (press == WpdAgentV3Press::ReturnToAutomatic) {
                    add_pair_only(press, ReturnRefusal(*live, state.placement));
                } else if (press == WpdAgentV3Press::StartLive || press == WpdAgentV3Press::StopLive ||
                    press == WpdAgentV3Press::StepPosition) {
                    const auto own = std::ranges::find_if(live->presses, [press](const auto& item) {
                        return static_cast<WpdAgentV3Press>(item.press) == press;
                    });
                    if (own == live->presses.end() || (LiveRestartBlocked() && press == WpdAgentV3Press::StartLive))
                        state.presses.push_back({press, false, remaking});
                    else state.presses.push_back({press, own->allowed, own->reason});
                } else {
                    state.presses.push_back({press, false, remaking});
                }
            }
        } else if (calibration_hold) {
            // StopLive keeps the rule of v3 (stage 2's own row); every other row says the calibration's sentence.
            for (const auto press : kWpdAgentV3Presses) {
                if (press != WpdAgentV3Press::StopLive) {
                    state.presses.push_back({press, false, calibration_hold->sentence});
                    continue;
                }
                const auto stop = std::ranges::find_if(live->presses, [](const auto& item) { return item.press == WpdAgentV2Press::StopLive; });
                if (stop != live->presses.end()) state.presses.push_back({press, stop->allowed, stop->reason});
                else add(press, Code::LiveNotRunning);
            }
        } else if (SettingsBusy()) {
            // A read or a write of the settings screen holds both cameras (as a recording destination preparation does): nothing else is
            // pressed until it ends. The capture row says the capture refusal; the others say what the screen says.
            const auto busy_reason = boundaries_.settings_write.busy_text();
            for (const auto press : kWpdAgentV3Presses)
                state.presses.push_back({press, false, press == WpdAgentV3Press::CapturePair ? capture_reason : busy_reason});
        } else {
            for (const auto& press : live->presses)
                if (LiveRestartBlocked() && press.press == WpdAgentV2Press::StartLive)
                    state.presses.push_back({WpdAgentV3Press::StartLive, false, std::string(kCloseUnconfirmedReason)});
                else state.presses.push_back({static_cast<WpdAgentV3Press>(press.press), press.allowed, press.reason});
            state.presses.push_back({WpdAgentV3Press::CapturePair, !capture, std::string(capture_reason)});
            add_pair_only(WpdAgentV3Press::ReturnToAutomatic, ReturnRefusal(*live, state.placement));
            // The release does not wait for Live to start again (#466), but a capture whose close was not confirmed is never released: the
            // row says the sentence of the StartLive row for it, and the press is refused (Press).
            if (capture_close_unconfirmed_)
                state.presses.push_back({WpdAgentV3Press::ReleaseCameraHold, false, std::string(kCloseUnconfirmedReason)});
            else add(WpdAgentV3Press::ReleaseCameraHold, ReleaseAvailability(ReleaseSessionsClear(*live), holds));
            add(WpdAgentV3Press::ApproveCaptureSettings, ApprovalAvailability(state.settings.status));
        }

        // Every camera that was found runs (LivePresentOf is Live when none is missing). A camera that the search missed says so on its row
        // and has no press; the camera that was found has its own (#460).
        const auto absent_aliases = AbsentAliases();
        const bool pair_live = LivePresentOf(*live, absent_aliases);
        const bool write_blocked = FocusConnected() && !capture_ && pair_live && SettingsWriteBlocked();
        for (const auto& camera : state.cameras) {
            const bool absent = std::ranges::find(absent_aliases, camera.alias) != absent_aliases.end();
            state.focus.push_back(FocusRow(camera, pair_live && !absent, write_blocked, absent));
        }
        // The capture and the recording destination branches above already wrote the whole fixed table.
        if (!capture_ && !calibration_hold && !PreparationBlocksControls() && !SettingsBusy() && !RemakeRunning()) {
            for (const auto press : {WpdAgentV3Press::AutoFocus, WpdAgentV3Press::FocusNear, WpdAgentV3Press::FocusFar}) {
                const bool allowed = std::ranges::any_of(state.focus, [press](const auto& row) { return FocusAction(row, press).allowed; });
                add(press, allowed ? std::nullopt : std::optional{Code::FocusUnavailable});
            }
            // The row and the press are judged by one function (AutoAdjustRefusal), as ReturnToAutomatic's are.
            add_pair_only(WpdAgentV3Press::AutoAdjust, AutoAdjustRefusal(*live));
        }
        // The row that says the retake does not bring Live View back for this result: a copy only, like the row of the kept start above, and
        // placed after the table of presses is complete because it is true only while StartLive is allowed. It is the last row, never drops
        // another row, and never stands with the kept-start row (a result that keeps the start is excluded by the fourth condition).
        if (result_shown && state.capture.result && SupportsResultDismiss() &&
            std::ranges::find(state.capture.result->choices, WpdAgentV3Choice::Retake) != state.capture.result->choices.end() &&
            !(live_owed_run_ && *live_owed_run_ == state.capture.result->run_id) &&
            std::ranges::none_of(state.cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Live; }) &&
            std::ranges::any_of(state.presses, [](const auto& item) { return item.press == WpdAgentV3Press::StartLive && item.allowed; }) &&
            state.capture.result->rows.size() < kWpdAgentV3MaxRows) {
            state.capture.result->rows.push_back(
                {std::string(text::kLiveStoppedRowKind), std::string(text::kLiveStoppedRowText)});
        }
        AddLiveAndSwapRows(state);
        if (CheckWpdAgentV3State(state, &aliases)) return WpdAgentV3Rejection::AgentFailure;
        if (!WpdAgentV3HoldsInOrder(state)) return WpdAgentV3Rejection::AgentFailure;
        visible_holds_ = holds.holds;
        return state;
    }

    // The rows of capture.rows that are about the place of the live picture (#453). They are copies in the state only, after the table of
    // presses is complete, and are made from what the Agent knows: the cameras, the press table, the clock of the Agent and the mark of the
    // position machine. None of them is kept, sent to a camera or made by a press, and the rows are never longer than the limit.
    //  - liveStarting: no capture runs and a camera is still starting (the seconds are counted from the start that the Agent sent);
    //  - liveIdle: every camera is stopped, no capture runs or is shown (capture.status none, or the kept result was put away), and StartLive
    //    can be pressed now (with no row, the reason of the press is what is said);
    //  - cameraMissing: a registered camera was not found when Live started, so Live runs on the one that was found (#460), and no capture
    //    runs;
    //  - drawingSwap: a result of a pair capture was put away and the position was neither asked for again, moved by hand nor used for a
    //    capture since, it is not set by hand, and the press of the button 自動調整 is allowed now (with no estimate to ask for, the press
    //    would be refused and the row would advise it in vain);
    //  - captureRoomLow: no capture runs or is shown and the PC has little room for photographs (#469). Not said when the capture is already
    //    refused with the sentence of that reason, and not beside a result: the result of a capture of the pair or of one camera has the
    //    row itself, and the result of a calibration's composite and a remade version say nothing of the room (the next press does).
    // The order is the order of these five.
    void AddLiveAndSwapRows(WpdAgentV3StatePayload& state) {
        namespace text = capture_stage_text;
        const bool starting = !capture_ && std::ranges::any_of(state.cameras, [](const WpdAgentCameraStatus& camera) {
            return camera.state == WpdAgentCameraState::Starting;
        });
        if (starting) {
            // A start that the Agent did not send itself (one of the calibration, or of a host) is counted from the first state that shows it.
            if (!live_start_sent_at_) live_start_sent_at_ = Now();
            live_start_seen_ = true;
        } else if (live_start_seen_ || (!state.cameras.empty() &&
            std::ranges::all_of(state.cameras, [](const WpdAgentCameraStatus& camera) { return camera.state == WpdAgentCameraState::Live; }))) {
            // The start is over: a camera was seen starting and none is now, or every camera is live although no state showed one starting.
            // Without the second case the moment of a start that was never seen would stay, and a later start that the Agent did not send
            // would be counted from it. A start that was sent and is not shown yet (the cameras are still stopped) keeps its moment.
            live_start_sent_at_.reset();
            live_start_seen_ = false;
        }
        const auto add = [&state](std::string_view kind, std::string text) {
            if (state.capture.rows.size() < kWpdAgentV3MaxRows) state.capture.rows.push_back({std::string(kind), std::move(text)});
        };
        // No capture is shown: none was made, or the result that is kept was put away by a person (the status stays ended for it).
        const bool nothing_shown = state.capture.status == WpdAgentV3CaptureStatus::None ||
            (state.capture.status == WpdAgentV3CaptureStatus::Ended && capture_result_ && result_put_away_run_ &&
                *result_put_away_run_ == capture_result_->run_id);
        if (starting) {
            const auto elapsed = std::chrono::duration<double>(Now() - *live_start_sent_at_).count();
            add(text::kLiveStartingRowKind, text::LiveStartingRowText(text::LiveElapsedText(elapsed)));
        } else if (!capture_ && nothing_shown && !state.cameras.empty() &&
            std::ranges::all_of(state.cameras, [](const WpdAgentCameraStatus& camera) { return camera.state == WpdAgentCameraState::Stopped; }) &&
            std::ranges::any_of(state.presses, [](const auto& item) { return item.press == WpdAgentV3Press::StartLive && item.allowed; })) {
            add(text::kLiveIdleRowKind, std::string(text::kLiveIdleRowText));
        }
        // A registered camera was not found when Live started (#460): the Live View shows the camera that was found only, and the row says
        // why the other one is not shown and what to do. It is not said while a capture runs (the capture rows are the capture's own).
        if (!capture_ && !AbsentAliases().empty()) add(text::kCameraMissingRowKind, std::string(text::kCameraMissingRowText));
        // The row advises the press of the button 自動調整, so it is said only while that press is allowed in the table above (the verdict
        // of AutoAdjustRefusal, and of the branches that hold every press back).
        if (!capture_ && PlacementAdvisesNewEstimate() &&
            std::ranges::any_of(state.presses, [](const auto& item) { return item.press == WpdAgentV3Press::AutoAdjust && item.allowed; }))
            add(text::kDrawingSwapRowKind, std::string(text::kDrawingSwapRowText));
        if (!capture_ && nothing_shown) {
            const auto room = CaptureRoomNow(RoomRead::for_view);
            const bool said = room.room == CaptureRoom::full && !state.capture.allowed.allowed &&
                state.capture.allowed.reason == capture_stage_text::kStorageFullReasonText;
            if (!said) wpd_agent_v3_session_detail::AddCaptureRoomRow(state.capture.rows, room);
        }
    }

    // The position machine says that a result of a pair capture was put away and nothing has happened to the position since, and the position
    // is not set by hand (a position set by hand is not advised away: the button would replace it).
    bool PlacementAdvisesNewEstimate() {
        if constexpr (requires(Stage2Session& stage) { stage.PlacementView(); }) {
            const auto view = stage2_.PlacementView();
            return view && view->result_closed && !view->hand_wanted &&
                view->source != std::remove_cvref_t<decltype(view->source)>::manual;
        } else {
            return false;
        }
    }

    // The mark that a result of a pair capture was put away, and the mark taken off. A stage 2 session with no position machine has neither.
    void MarkPlacementResultClosed() {
        if constexpr (requires(Stage2Session& stage) { stage.MarkPlacementResultClosed(); }) stage2_.MarkPlacementResultClosed();
    }
    void ClearPlacementResultClosed() {
        if constexpr (requires(Stage2Session& stage) { stage.ClearPlacementResultClosed(); }) stage2_.ClearPlacementResultClosed();
    }

    WpdAgentStillClock::time_point Now() const {
        return boundaries_.clock ? boundaries_.clock() : WpdAgentStillClock::now();
    }
    // The Agent sent a start of Live View now: the seconds of the row "liveStarting" are counted from here.
    void NoteLiveStartSent() {
        live_start_sent_at_ = Now();
        live_start_seen_ = false;
    }

    bool SupportsRecordingDestinationPreparation() const noexcept {
        return static_cast<bool>(boundaries_.prepare_recording_destination);
    }

    // The optional cameraSettings operation and CameraSettings press: only in a build that has the settings write.
    bool SupportsCameraSettings() const noexcept { return boundaries_.settings_write.supported(); }

    WpdAgentV3CameraSettings CameraSettings() {
        if (!SupportsCameraSettings()) throw std::runtime_error("camera settings are unavailable");
        return boundaries_.settings_write.state(SettingsConditions());
    }

    // The optional calibration operation and Recalibration press (#351, #439): only in a build that has the recalibration.
    bool SupportsCalibration() const noexcept { return CalibrationConnected(); }

    WpdAgentV3Calibration Calibration() {
        if (!SupportsCalibration()) throw std::runtime_error("the calibration is unavailable");
        return boundaries_.recalibration.state(RecalibrationFacts());
    }

    // The optional oneCameraCapture operation and CaptureOne press (#351): only an Agent that gave the session the freezing of a one-camera
    // capture. The answer lists the cameras that can be asked for (the registered pair, in the order of hello), the sentence of each
    // button, and whether that button can be pressed now with the sentence that says why not. The verdict is the one of the press:
    // CaptureRefusal with the kind one_camera is called by Press for CaptureOne and by CaptureOneVerdict here, and the sentence is the one
    // the CapturePair row says for the same refusal (CaptureSayOf). Today the verdict does not depend on which camera is asked for, so every
    // entry carries the same one.
    bool SupportsOneCameraCapture() const noexcept { return static_cast<bool>(boundaries_.freeze_one_camera); }

    WpdAgentV3OneCameraCapture OneCameraCapture() {
        if (!SupportsOneCameraCapture()) throw std::runtime_error("the capture of one camera is unavailable");
        WpdAgentV3OneCameraCapture answer;
        const auto aliases = RegisteredAliases();
        if (aliases != std::vector<std::string>{"CAM-A", "CAM-B"}) return answer;
        const auto verdict = CaptureOneVerdict();
        // A camera that was not found when Live started (#460) has no button: the list holds the cameras that were found, in the order of hello.
        const auto absent = AbsentAliases();
        for (const auto& alias : aliases) {
            if (std::ranges::find(absent, alias) != absent.end()) continue;
            answer.cameras.push_back({alias, capture_stage_text::DescribeOneCameraButton(alias), verdict.allowed, verdict.reason});
        }
        return answer;
    }

    // The optional afArea operation and MoveAfArea press (#351, #426): only an Agent that gave the session both entrances of the move of the
    // AF frame and the focus entrance (the AF row of a camera is read through the focus turn). The answer is made by the entrance, once for
    // all the cameras of hello, from what each camera keeps; the session gives it the one reason that holds every camera back (a capture, a
    // preparation, the calibration, the settings screen, Live that does not run, a settings write that is not confirmed, an estimate).
    bool SupportsAfArea() const noexcept { return AfAreaConnected(); }

    std::string AfAreaResponse(std::string_view request_id) {
        if (!AfAreaConnected()) throw std::runtime_error("the move of the AF frame is unavailable");
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        return boundaries_.af_area_answer(stage2_, request_id, RegisteredAliases(), AfAreaHoldReason(*live));
    }

    // The optional afAreaJoined operation and the press MoveAfAreaJoined (#442): an Agent that gave the session the
    // entrances of the move of both frames. The answer is made by the entrance from what the
    // cameras keep and from the picture that is shown, with the same one reason that holds every camera back as afArea.
    bool SupportsAfAreaJoined() const noexcept { return AfAreaJoinedConnected(); }

    std::string AfAreaJoinedResponse(std::string_view request_id) {
        if (!AfAreaJoinedConnected()) throw std::runtime_error("the move of both AF frames is unavailable");
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        return boundaries_.af_area_joined_answer(stage2_, request_id, RegisteredAliases(), AfAreaHoldReason(*live, true));
    }

    // The optional afAreaMarks operation (#442): an Agent that gave the session the entrance of the marks together with the move of the AF
    // frame. It is a read of what the cameras hold; it changes no state of the session and sends nothing to a camera.
    bool SupportsAfAreaMarks() const noexcept { return AfAreaConnected() && static_cast<bool>(boundaries_.af_area_marks_answer); }

    std::string AfAreaMarksResponse(std::string_view request_id) {
        if (!SupportsAfAreaMarks()) throw std::runtime_error("the marks of the AF frames are unavailable");
        return boundaries_.af_area_marks_answer(stage2_, request_id, RegisteredAliases());
    }

    // The optional seamView operation (#351, #418): every Agent has it. It returns the answer that the last capture made once, when it saved and
    // verified its composite (WpdAgentStillCaptureCompletion::seam_view), and nothing else: it does not read a file, touch a camera, a hold,
    // the Live View or a capture, and it changes no state of the session. Not present while a capture runs, and not present for a result that
    // is not the one that the answer was made for (the run id of the answer is the run id of the result that State shows).
    bool SupportsSeamView() const noexcept { return true; }

    WpdAgentV3SeamView SeamView() const {
        if (capture_ || !seam_view_ || !capture_result_ || capture_result_->run_id != seam_view_->run_id) return {};
        return *seam_view_;
    }

    // The optional resultAdjust (#445): on when the session can capture a pair (the still capture boundary is connected) and was given the
    // check of a hand step on the result screen.
    bool SupportsResultAdjust() const noexcept {
        return CaptureConnected() && static_cast<bool>(boundaries_.result_hand_checker);
    }

    // The optional press DismissResult (#449): on when the session can capture (the still capture boundary is connected) and keeps Live View
    // stopped while a result is on the screen. It has no operation of its own and no answer but PressAccepted.
    bool SupportsResultDismiss() const noexcept { return CaptureConnected() && boundaries_.hold_live_for_result; }

    // The optional resultOriginals (#458): on when the session can capture (the still capture boundary is connected), as for resultAdjust. It
    // has no press. The answer is the one of ResultOriginalsOf for the result that State shows; it reads no file, no hold and no camera, and
    // changes nothing in the session. While a capture runs no result is shown, so nothing is offered.
    bool SupportsResultOriginals() const noexcept { return CaptureConnected(); }

    WpdAgentV3ResultOriginals ResultOriginals() const {
        if (!SupportsResultOriginals()) throw std::runtime_error("the saved originals of the result are unavailable");
        return capture_ ? ResultOriginalsOf(std::nullopt) : ResultOriginalsOf(capture_result_);
    }

    // The optional operation readSendsEnded (#451): on when the stage 2 session can say whether the Live session was not confirmed closed and
    // whether a Live start, worker or close is under way (LiveBlocked and LiveWorkersIdle). A stage 2 session without them does not offer it,
    // and an Agent built on one refuses the operation as one it does not know.
    static constexpr bool kStage2ReportsSends = requires(Stage2Session& stage) {
        stage.LiveBlocked();
        stage.LiveWorkersIdle();
    };
    bool SupportsSendsEnded() const noexcept { return kStage2ReportsSends; }

    // Whether the Agent sends nothing more to any camera in this process (#451). True only when both hold:
    //   1. Something refuses StartLive for good: a capture, preparation or settings close that was not confirmed, or the stage 1 session's
    //      block. None of them is ever cleared in this process.
    //   2. Nothing that sends to a camera or writes is running: no capture (a calibration shot included), no recording destination
    //      preparation (its worker or its unconfirmed close), no settings read or write, no remake of the composite, no focus press, no
    //      calibration shot waiting to be taken or flow that computes, writes or composes, and no Live start, worker or close of stage 1.
    // The answer is kept once it is true (sends_ended_) and the paths that could begin new work are closed from then on (see its uses), so
    // that it never turns back to false. Reads only: it opens nothing and sends nothing to a camera. The read of the mat tilt, the preview
    // of the result and the check of a hand step are not in the list: they decode saved photos or read frames and never send to a camera.
    bool CameraSendsEnded() {
        if (!SupportsSendsEnded()) return false;
        if (sends_ended_) return true;
        const bool latched = capture_close_unconfirmed_ || settings_close_unconfirmed_ || preparation_close_unconfirmed_ || Stage1LiveBlocked();
        if (!latched) return false;
        const bool nothing_running = !capture_ && !preparation_worker_.valid() && !SettingsBusy() && !RemakeRunning() && !KeepRunning() &&
            !FocusBusy() && !CalibrationWorking() && Stage1WorkersIdle();
        if (!nothing_running) return false;
        sends_ended_ = true;
        return true;
    }

    // The answer to resultAdjust for the result that State shows: whether its composite can be adjusted by hand and made again from the saved
    // photos, what was entered, how the last check or remake went, and which buttons can be pressed. Reads no file and no camera.
    WpdAgentV3ResultAdjust ResultAdjust() {
        if (!SupportsResultAdjust()) throw std::runtime_error("the hand adjustment of the result is unavailable");
        namespace say = result_adjust_text;
        WpdAgentV3ResultAdjust answer;
        answer.adjust_serial = adjust_serial_;
        if (capture_ || !capture_result_) return answer;
        answer.run_id = capture_result_->run_id;
        answer.revision = capture_result_->revision.value_or(1U);
        switch (AdjustOffer()) {
        case AdjustOffered::no_composite: return answer;
        case AdjustOffered::not_offered:
            answer.rows.push_back(say::NotOfferedText());
            return answer;
        case AdjustOffered::condition_changed:
            answer.rows.push_back(say::ConditionChangedText());
            return answer;
        case AdjustOffered::offered: break;
        }
        const auto& adjust = *result_adjust_;
        answer.available = true;
        answer.status = adjust.status;
        answer.entered = say::EnteredText(adjust.delta);
        const bool keep_connected = KeepConnected();
        answer.rows.push_back(say::HeadingText());
        answer.rows.push_back(say::OnlyThisSheetText(keep_connected));
        // #471: a result of a placement that has no calibration of its own says why its position cannot be kept.
        if (keep_connected && adjust.basis.provisional) answer.rows.push_back(say::KeepNeedsCalibrationText());
        if (keep_ && keep_->run_id == adjust.run_id) {
            answer.rows.push_back(say::KeepingText());
        } else if (remake_) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(WpdAgentStillClock::now() - remake_->started).count();
            answer.rows.push_back(say::RemakingText(static_cast<std::uint32_t>(std::clamp<long long>(elapsed, 0, 999999))));
        } else if (ResultStepChecking()) {
            // The sentence of the live view's check, with the steps that wait behind it (#446).
            answer.rows.push_back(LiveHandBusyText(static_cast<unsigned>(pending_steps_.size())));
        } else if (adjust.status == WpdAgentV3ResultAdjustStatus::Failed && adjust.failure) {
            answer.rows.push_back(say::RemakeFailedText(*adjust.failure));
        } else if (adjust.step_refusal) {
            answer.rows.push_back(say::StepsDroppedText(*adjust.step_refusal, adjust.steps_dropped));
        } else if (adjust.keep_failure) {
            answer.rows.push_back(say::KeepFailedText(*adjust.keep_failure));
        } else if (adjust.kept_delta && adjust.delta == *adjust.kept_delta) {
            // The amount on the screen is the amount that was kept as the calibration.
            answer.rows.push_back(say::KeptText());
            if (adjust.kept_position_only) answer.rows.push_back(say::KeepPositionOnlyText());
        }
        answer.allowed = AdjustAllowed();
        return answer;
    }

    // The optional resultPreview (#446): on with resultAdjust when the session was given the encoder of the crops.
    bool SupportsResultPreview() const noexcept {
        return SupportsResultAdjust() && static_cast<bool>(boundaries_.result_preview_encoder);
    }

    // The sentence of a read of the two saved photos: the first read for a result says that it is the first, a read after the photos were
    // let go of (the same result, another version or a later press) says that they are read again. A result of another run reads as the first.
    std::string PreviewLoadingText() const {
        namespace say = result_preview_text;
        return capture_result_ && !preview_loaded_run_.empty() && preview_loaded_run_ == capture_result_->run_id
            ? say::ReloadingText() : say::LoadingText();
    }

    // The answer to resultPreview for the result that State shows: the number of the preview, what is being done for it and its sentences,
    // and the crop `slot` of the preview only when it is shown and `asked_serial` is its number. Reads no file and no camera, starts
    // nothing and changes nothing (the saved photos are read only after a press, by Tick).
    WpdAgentV3ResultPreview ResultPreviewAnswer(std::optional<WpdAgentV3SeamCropSlot> slot, std::uint32_t asked_serial) const {
        if (!SupportsResultPreview()) throw std::runtime_error("the preview of the result is unavailable");
        namespace say = result_preview_text;
        using Status = WpdAgentV3ResultPreviewStatus;
        WpdAgentV3ResultPreview answer;
        answer.preview_serial = preview_.serial;
        if (capture_ || !capture_result_) return answer;
        answer.run_id = capture_result_->run_id;
        const auto revision = capture_result_->revision.value_or(1U);
        answer.revision = revision;
        switch (AdjustOffer()) {
        case AdjustOffered::no_composite: return answer;
        case AdjustOffered::not_offered:
            answer.rows.push_back(say::SavedText(revision));
            return answer;
        case AdjustOffered::condition_changed:
            answer.rows.push_back(result_adjust_text::ConditionChangedText());
            return answer;
        case AdjustOffered::offered: break;
        }
        // No preview is wanted for what the screen holds now (Δ is the shown version's, a remake runs, or no press asked for one yet).
        const auto wanted = PreviewTarget();
        if (!wanted) {
            answer.rows.push_back(say::SavedText(revision));
            return answer;
        }
        // Δ moved since the last tick: the preview of the new Δ is not asked for yet, and the pictures held are not of it.
        if (wanted != preview_.target) {
            answer.status = preview_source_ ? Status::Drawing : Status::Loading;
            answer.rows.push_back(preview_source_ ? say::DrawingText(preview_.shown_delta.has_value()) : PreviewLoadingText());
            return answer;
        }
        answer.status = preview_.status;
        switch (preview_.status) {
        case Status::None:
            answer.rows.push_back(say::SavedText(revision));
            break;
        case Status::Loading:
            answer.rows.push_back(PreviewLoadingText());
            break;
        case Status::Drawing:
            answer.rows.push_back(say::DrawingText(preview_.shown_delta.has_value()));
            break;
        case Status::Shown:
            answer.rows.push_back(say::ShownText(revision));
            if (preview_.photo_correction_may_differ) answer.rows.push_back(say::PhotoCorrectionMayDifferText());
            break;
        case Status::Failed:
            answer.rows.push_back(say::FailedText(preview_.failure.value_or(say::Failure::internal)));
            break;
        }
        // A picture is given for the number it was drawn for only: never one of another Δ.
        if (preview_.status == Status::Shown && slot && asked_serial == preview_.serial) {
            for (std::size_t i = 0; i < preview_.places.size(); ++i) {
                if (preview_.places[i].slot != *slot || preview_.jpeg[i].empty()) continue;
                answer.crop = WpdAgentV3ResultPreviewCrop{preview_.places[i], preview_.jpeg[i]};
                break;
            }
        }
        return answer;
    }

    WpdAgentV3RecordingDestinationPreparation RecordingDestinationPreparation() {
        using Status = WpdAgentV3RecordingDestinationPreparationStatus;
        using wpd_agent_v3_session_detail::PreparationResultText;
        if (preparation_worker_.valid())
            return {Status::Running, false, std::string(PreparationControlReason()),
                {{"CAM-A", rig_layout_text::PreparationWaitSentence(RigPlacementNow())},
                 {"CAM-B", rig_layout_text::PreparationOrderSentence(RigPlacementNow())}}};
        if (preparation_attempted_) {
            std::string_view reason = "2台分の準備が完了しませんでした。";
            if (preparation_close_unconfirmed_) reason = PreparationControlReason();
            else if (preparation_result_ && preparation_result_->Ready()) reason = "2台とも本体メモリーへの準備ができました。";
            if (preparation_result_)
                return {Status::Finished, false, std::string(reason),
                    {{"CAM-A", PreparationResultText(preparation_result_->camera_a)},
                     {"CAM-B", PreparationResultText(preparation_result_->camera_b)}}};
            const auto row = preparation_close_unconfirmed_ ? std::string(reason) : PreparationResultText(std::nullopt);
            return {Status::Finished, false, std::string(reason), {{"CAM-A", row}, {"CAM-B", row}}};
        }

        const auto idle = [](std::string reason) {
            return WpdAgentV3RecordingDestinationPreparation{Status::Idle, reason.empty(), std::move(reason),
                {{"CAM-A", "未実施です。"}, {"CAM-B", "未実施です。"}}};
        };
        if (!SupportsRecordingDestinationPreparation())
            return idle("この撮影用アプリでは記録先を準備できません。");
        const auto state = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&state);
        if (!live) return idle("カメラの状態を確認できませんでした。");
        const auto refusal = PreparationRefusal(*live, RegisteredAliases(), MapDigest());
        if (!refusal) return idle(std::string{});
        // A close that was not confirmed, the stop of stage 1 and the end of sends share the code of a running Live View in the press's
        // refusal. Stopping Live View does not make the preparation possible then, so the reason says what is true: the close.
        if (*refusal == Code::LiveRunning && (LiveRestartBlocked() || Stage1LiveBlocked() || sends_ended_))
            return idle(std::string(capture_stage_text::DescribePreparationBlock(capture_stage_text::PreparationBlock::CloseUnconfirmed)));
        return idle(std::string(wpd_agent_v3_session_detail::RefusalText(*refusal)));
    }

    // Called only by the future non-shooting preflight while the host lock is held. Pipe input never supplies these values.
    void ObservePreflightSettings(std::string_view digest, const WpdAgentCaptureSettingsValues& first,
        const WpdAgentCaptureSettingsValues& second) {
        using namespace wpd_agent_v3_session_detail;
        settings_ = {};
        if (!ValidMapDigest(digest) || digest != MapDigest() || !ValidSettingsLengths(first) || !ValidSettingsLengths(second)) return;
        const bool different = first != second;
        if (!WpdAgentCaptureSettingsPairAllowed(first, second)) {
            if (!different) return;
            settings_.map_digest = digest;
            settings_.serial = NewSettingsSerial();
            settings_.status = WpdAgentV3SettingsStatus::Mismatch;
            const auto differences = SettingDifferences(first, second);
            if (!differences.empty()) settings_.difference = differences.front();
            return;
        }
        auto left = SummarizeSettings(first);
        if (!left.Valid()) return;
        if (different) {
            auto right = SummarizeSettings(second);
            auto differences = SettingDifferences(first, second);
            if (!right.Valid() || differences.empty()) return;
            settings_.pair = text::SettingsPairSummary{std::move(left), std::move(right), std::move(differences)};
        } else {
            settings_.summary = std::move(left);
        }
        settings_.map_digest = digest;
        settings_.serial = NewSettingsSerial();
        const auto record = WpdAgentCaptureApprovalRecord(digest, first, second);
        settings_.record.assign(record.begin(), record.end());
        settings_.status = MatchesApprovedRecord() ? WpdAgentV3SettingsStatus::Approved : WpdAgentV3SettingsStatus::NotApproved;
    }

    std::optional<WpdAgentV3PressCode> Press(const WpdAgentV3Request& request) {
        using Press = WpdAgentV3Press;
        using Code = WpdAgentV3PressCode;
        if (request.press == Press::Recalibration) return PressRecalibration(request);
        if (request.press == Press::CameraSettings) return PressCameraSettings(request);
        if (request.press == Press::AdjustResult) return PressAdjustResult(request);
        if (request.press == Press::DismissResult) return PressDismissResult(request);
        if (PreparationBlocksControls()) {
            if (request.press == Press::PrepareRecordingDestination && preparation_worker_.valid()) return Code::CaptureRunning;
            if (request.press == Press::StopLive) return Code::LiveNotRunning;
            // The placement of the cameras is not changed while the cameras are being prepared: refused by its code, before the throw.
            if (IsRigLayoutPress(request.press)) return Code::CaptureRunning;
            throw std::runtime_error("recording destination transaction still owns the camera boundary");
        }
        if (capture_) {
            if (request.press != Press::StopLive) return Code::CaptureRunning;
            if (!CanStopCapture()) return Code::LiveNotRunning;
            capture_->control->stop_requested.store(true);
            return std::nullopt;
        }
        // A remake of the result's composite from the saved photos (#445) uses no camera: Live, the hand steps of the live view and
        // ReturnToAutomatic are judged as always, and CapturePair by CaptureRefusal (the holds first); every other press waits for it.
        if (RemakeRunning() && request.press != Press::StartLive && request.press != Press::StopLive &&
            request.press != Press::StepPosition && request.press != Press::ReturnToAutomatic && request.press != Press::CapturePair)
            return Code::CaptureRunning;
        // The calibration, while it is open, may refuse the press in its kind (R0 §3.3). An Agent without it refuses nothing here.
        if (const auto refusal = CalibrationRefusalFor(CalibrationKindOf(request.press))) return refusal->code;
        if (SettingsBusy()) return SettingsBusyRefusal(request.press);
        if (IsRigLayoutPress(request.press)) return PressRigLayout(request);
        if (request.press == Press::StartLive || request.press == Press::StopLive || request.press == Press::StepPosition) {
            if (LiveRestartBlocked() && request.press == Press::StartLive)
                throw std::runtime_error("capture session close was not confirmed");
            // The settings panel stands where the Live area was: Live is not started by hand while it is open, as the preview's button
            // cannot be pressed then (CanRestartPreview has !PanelHoldsLive). Nothing is sent, the panel and the view stay.
            if (SettingsPanelOpen() && request.press == Press::StartLive) return SettingsBusyRefusal(request.press);
            WpdAgentV2Request forwarded;
            forwarded.operation = WpdAgentV2Operation::Press;
            forwarded.press_id = request.press_id;
            forwarded.press = static_cast<WpdAgentV2Press>(request.press);
            forwarded.camera_alias = request.camera_alias;
            forwarded.direction = request.direction;
            forwarded.size = request.size;
            forwarded.seen_serial = request.seen_serial;
            if (stage2_.Press(forwarded)) {
                // Live starts again: the confirmation or the result of the settings screen ends (as the preview's "ライブ再開" does through
                // DiscardSettingsView). The panel is not open here: a press while it stands is refused above.
                if (request.press == Press::StartLive) {
                    ClearSettingsView();
                    // A person started Live View: the start that was kept for the result on the screen is not needed (#449).
                    DropLiveOwed("live_started");
                    NoteLiveStartSent();
                }
                return std::nullopt;
            }
            return request.press == Press::StartLive ? Code::LiveRunning : Code::LiveNotRunning;
        }
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        if (request.press == Press::PrepareRecordingDestination) {
            if (!SupportsRecordingDestinationPreparation() || preparation_attempted_)
                throw std::runtime_error("recording destination preparation is unavailable");
            auto digest = MapDigest();
            if (const auto refusal = PreparationRefusal(*live, RegisteredAliases(), digest)) return refusal;
            BeginPreparation(std::move(digest));
            return std::nullopt;
        }
        // A recording destination transaction never reaches here: the check at the top refuses every press.
        if (request.press == Press::AutoFocus || request.press == Press::FocusNear || request.press == Press::FocusFar) {
            if (!LiveFor(*live, request.camera_alias) || capture_close_unconfirmed_) return Code::LiveNotRunning;
            const auto camera = std::ranges::find(live->cameras, request.camera_alias, &WpdAgentCameraStatus::alias);
            if (camera == live->cameras.end() || !FocusConnected()) return Code::FocusUnavailable;
            if (SettingsWriteBlocked()) return Code::SettingsWriteHold;
            if (!FocusAction(FocusRow(*camera, true, false), request.press).allowed) return Code::FocusUnavailable;
            // The estimate's frames are held before the turn is reserved, so that its worker never takes a pair once the press is reserved.
            HoldEstimateForFocus(true);
            if (!boundaries_.reserve_focus(stage2_, camera->alias, request.press)) {
                HoldEstimateForFocus(boundaries_.focus_busy(stage2_));
                return Code::FocusUnavailable;
            }
            return std::nullopt;
        }
        // MoveAfArea (#351, #426): the move of the AF frame to the clicked pixel. Judged as a focus press is (Live runs, the camera is one of the
        // running cameras, no settings write is unconfirmed, no estimate is asked for or runs) and taken as one reservation of that camera's
        // turn. What it comes to is the camera's: Reserved and NotSent are both answers (the sentence of a click that sent nothing is on the
        // camera's row of the next afArea answer), Refused is focusUnavailable. It reads no hand position, position in force, composite,
        // estimate, approval or serial and changes none of them. The estimate's frames are held by Tick while the turn is busy, as for a focus
        // press. A capture, a preparation, the calibration and the settings screen were refused above.
        if (request.press == Press::MoveAfArea) {
            if (!AfAreaConnected()) throw std::logic_error("the move of the AF frame is unavailable");
            if (!LiveFor(*live, request.camera_alias) || capture_close_unconfirmed_) return Code::LiveNotRunning;
            const auto camera = std::ranges::find(live->cameras, request.camera_alias, &WpdAgentCameraStatus::alias);
            if (camera == live->cameras.end()) return Code::FocusUnavailable;
            if (SettingsWriteBlocked()) return Code::SettingsWriteHold;
            if (EstimateAskedOrRunning()) return Code::FocusUnavailable;
            switch (boundaries_.af_area_press(stage2_, camera->alias, request.af_seen_frame, request.af_frame_width, request.af_frame_height,
                request.af_x, request.af_y)) {
            case WpdAgentAfAreaPress::Reserved:
            case WpdAgentAfAreaPress::NotSent: return std::nullopt;
            case WpdAgentAfAreaPress::Refused: return Code::FocusUnavailable;
            }
            return Code::FocusUnavailable;
        }
        // MoveAfAreaJoined (#442): judged as MoveAfArea is (Live runs, no settings write is unconfirmed, no estimate is
        // asked for or runs), with no camera of their own: the entrance reads the picture that is shown and asks each camera once. Reserved and
        // NotSent are both answers (the sentence is in the answer to afAreaJoined), Refused is focusUnavailable. A capture, a preparation, the
        // calibration and the settings screen were refused above. It reads no hand position, position in force, composite serial of the
        // press, estimate or approval, and changes none.
        if (request.press == Press::MoveAfAreaJoined) {
            if (!AfAreaJoinedConnected()) throw std::logic_error("the move of both AF frames is unavailable");
            if (!Live(*live) || capture_close_unconfirmed_) return Code::LiveNotRunning;
            if (SettingsWriteBlocked()) return Code::SettingsWriteHold;
            if (EstimateAskedOrRunning()) return Code::FocusUnavailable;
            const auto aliases = RegisteredAliases();
            const auto pressed = boundaries_.af_area_joined_press(stage2_, aliases, request.af_seen_frame, request.af_joined_seen_serial,
                request.af_frame_width, request.af_frame_height, request.af_x, request.af_y);
            switch (pressed) {
            case WpdAgentAfAreaPress::Reserved:
            case WpdAgentAfAreaPress::NotSent: return std::nullopt;
            case WpdAgentAfAreaPress::Refused: return Code::FocusUnavailable;
            }
            return Code::FocusUnavailable;
        }
        const auto placement = CurrentPlacement(*live);
        if (request.press == Press::ReturnToAutomatic) {
            if (const auto refusal = ReturnRefusal(*live, placement)) return refusal;
            if (boundaries_.return_to_automatic(stage2_, request.seen_serial)) return std::nullopt;
            return Code::NoManualPosition;
        }
        // "自動調整" (#437). A capture or a recording destination preparation never reaches here (the checks at the top). Taken: the stage 2
        // session's button of the development preview, with the serial of the picture the person saw. A stale serial, a position corrected from
        // the photos that is being drawn and a hand step on its way are taken and change nothing, and the band's handNotice row says why in the
        // development preview's words; a press while an estimate is asked for or runs is taken and adds nothing.
        if (request.press == Press::AutoAdjust) {
            if (const auto refusal = AutoAdjustRefusal(*live)) return refusal;
            if (boundaries_.auto_adjust(stage2_, request.seen_serial)) return std::nullopt;
            return Code::AutoAdjustUnavailable;
        }
        const auto digest = MapDigest();
        if (request.press == Press::ApproveCaptureSettings) return Approve(request.seen_settings_serial, digest);
        const auto aliases = RegisteredAliases();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (request.press == Press::CapturePair) {
            if (const auto refusal = CaptureRefusal(*live, holds, request.seen_serial, placement, CaptureKind::pair)) {
                LogWpdCapture(boundaries_.capture_log,
                    {{"stage", "request"}, {"outcome", "refused"}, {"reason", WpdAgentV3PressCodeName(*refusal)}});
                return refusal;
            }
            if (CaptureRoomRefusesPress()) return Code::CompositeNotReady;
            return BeginCapture(aliases, digest, request.seen_serial);
        }
        // CaptureOne: the refusals of CapturePair in the same situation (one function, so the same code) but for the composite, which a
        // capture of one camera does not make and so does not wait for (CaptureKind::one_camera), then the camera must be one of the
        // registered pair. The shutter goes to that one camera only (RunWpdAgentStillCaptureOne).
        if (request.press == Press::CaptureOne) {
            if (!SupportsOneCameraCapture()) throw std::runtime_error("the capture of one camera is unavailable");
            if (const auto refusal = CaptureRefusal(*live, holds, request.seen_serial, placement, CaptureKind::one_camera)) {
                LogWpdCapture(boundaries_.capture_log,
                    {{"stage", "request"}, {"outcome", "refused"}, {"reason", WpdAgentV3PressCodeName(*refusal)}});
                return refusal;
            }
            const bool registered_pair = aliases == std::vector<std::string>{"CAM-A", "CAM-B"};
            if (!registered_pair || (request.camera_alias != "CAM-A" && request.camera_alias != "CAM-B")) {
                LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "one_camera_target"}});
                return Code::CompositeNotReady;
            }
            // A camera that was not found when Live started has no shutter to press (#460): the press is refused as one for a camera that
            // is not one of the pair is, and the log says which of the two it was.
            if (const auto absent = AbsentAliases(); std::ranges::find(absent, request.camera_alias) != absent.end()) {
                LogWpdCapture(boundaries_.capture_log,
                    {{"stage", "request"}, {"outcome", "refused"}, {"reason", "one_camera_target_absent"}});
                return Code::CompositeNotReady;
            }
            if (CaptureRoomRefusesPress()) return Code::CompositeNotReady;
            const auto level = std::ranges::find(live->level, request.camera_alias, &WpdAgentV2LevelEntry::alias);
            return BeginCapture(aliases, digest, request.seen_serial, WpdAgentCapturePurpose::one_camera,
                request.camera_alias == "CAM-A" ? 0 : 1, level == live->level.end() ? std::string{} : level->position);
        }
        if (request.press == Press::ReleaseCameraHold) {
            if (capture_close_unconfirmed_) return Code::LiveRunning;
            const bool sessions_clear = ReleaseSessionsClear(*live);
            if (const auto refusal = ReleaseAvailability(sessions_clear, holds)) return refusal;
            const auto seen = std::find_if(visible_holds_.begin(), visible_holds_.end(), [&](const CameraHold& hold) {
                return static_cast<std::uint32_t>(hold.hold_serial) == request.seen_hold_serial;
            });
            if (seen == visible_holds_.end()) return Code::HoldChanged;
            return wpd_agent_v3_session_detail::ReleaseRefusal(ReleaseCameraHold(
                holds_, holds_location_, aliases, digest, seen->hold_serial, false, sessions_clear, seen->recovery));
        }
        throw std::logic_error("unknown stage 3 press");
    }

    // The facts of the calibration flow, every field from this one function. When the stage 2 state cannot be read every fact is on the
    // side that refuses (a capture runs, Live does not, the holds cannot be read). A recording destination preparation counts as a capture
    // that holds the cameras, a focus press that holds a camera keeps the composite from being ready, and a settings screen that reads or
    // writes counts as the settings write hold, as for CapturePair (CaptureRefusal).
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
        const bool preparation = PreparationBlocksControls();
        const bool focus_busy = FocusConnected() && boundaries_.focus_busy(stage2_);
        facts.capture_running = capture_.has_value() || capture_close_unconfirmed_ || preparation || RemakeRunning();
        facts.live_running = !capture_close_unconfirmed_ && !preparation && Live(*live);
        facts.composite_ready = !focus_busy && CaptureReady(*live, placement, facts.live_running, CaptureKind::pair);
        facts.hold_record_unreadable = !holds.holds_readable;
        facts.camera_hold = !holds.holds.empty();
        facts.settings_write_hold = SettingsWriteBlocked() || SettingsBusy();
        facts.sessions_closed = SessionsClosed(*live);
        return facts;
    }

    // A calibration shot. Admitted by the same refusal function as CapturePair (WpdAgentV3CapturePairRefusal: capture running, holds, Live,
    // the composite, the settings write hold, the lifetime of a capture) with the seen serial taken as P's own; begins the capture of `purpose`
    // through freeze_calibration_capture and the same BeginCapture. A refusal is a code of the CapturePair table and changes nothing. A press
    // that the PC has no room for (#469) brings its sentence with the code, because the code is the composite's.
    [[nodiscard]] WpdAgentRecalibrationShotBegin BeginCalibrationCapture(WpdAgentCapturePurpose purpose) {
        if (purpose != WpdAgentCapturePurpose::calibration_mat && purpose != WpdAgentCapturePurpose::calibration_drawing)
            throw std::logic_error("a calibration shot has the purpose of one of the two shots");
        if (capture_ || RemakeRunning()) return Code::CaptureRunning;
        // Only an Agent with the recalibration takes a calibration shot (the standard Agent never reaches freeze_calibration_capture).
        if (!CalibrationConnected() || !boundaries_.freeze_calibration_capture) return Code::CompositeNotReady;
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        const auto placement = CurrentPlacement(*live);
        const auto digest = MapDigest();
        const auto aliases = RegisteredAliases();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (const auto refusal = CaptureRefusal(*live, holds, placement.serial, placement, CaptureKind::pair)) return refusal;
        if (CaptureRoomRefusesPress())
            return {Code::CompositeNotReady, capture_stage_text::DescribeStorageFullCalibrationShot()};
        // The result before this shot is cleared when the shot is accepted; a refusal leaves it as it was.
        auto previous_result = std::move(capture_result_);
        const auto previous_purpose = result_purpose_;
        auto previous_adjust = std::move(result_adjust_);
        // The start of Live View that is kept for that result goes back with it when the shot is refused (#449).
        auto previous_owed = std::move(live_owed_run_);
        const bool previous_owed_one_camera = live_owed_one_camera_;
        live_owed_run_.reset();
        ClearCaptureResult();
        calibration_shot_.reset();
        calibration_shot_rows_.clear();
        const auto refused = BeginCapture(aliases, digest, placement.serial, purpose);
        if (refused) {
            capture_result_ = std::move(previous_result);
            result_purpose_ = previous_purpose;
            ReplaceResultAdjust(std::move(previous_adjust));
            live_owed_run_ = std::move(previous_owed);
            live_owed_one_camera_ = previous_owed_one_camera;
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
    // `seam_view`: the answer to seamView of that composite (the desk's tick gives it with the result), as FinishCapture keeps a pair's.
    // `remake` and `condition_in_force_sha256` (#471): the composite of a decided calibration is offered for the hand adjustment as a pair
    // capture's is, from the basis that the same Compose made of it. The live session still holds the condition of its last start (Live View
    // is started after the result), so the condition that the calibration read as the one in force when it composed is what says that the
    // composite's condition is in force (VouchResultCondition).
    void ShowCalibrationResult(WpdAgentV3Result result, WpdAgentCapturePurpose purpose,
        std::optional<WpdAgentV3SeamView> seam_view = std::nullopt, std::optional<WpdAgentRemakeBasis> remake = std::nullopt,
        std::string condition_in_force_sha256 = {}) {
        // Another result takes the screen: the start that was kept for the one before is not for this one (#449).
        DropLiveOwed("result_replaced");
        capture_result_ = std::move(result);
        result_purpose_ = purpose;
        seam_view_ = std::move(seam_view);
        std::optional<ResultAdjustState> adjust;
        if (purpose == WpdAgentCapturePurpose::calibration_decided && SupportsResultAdjust()) {
            adjust = ResultAdjustOf(std::move(remake), *capture_result_);
            if (adjust && !condition_in_force_sha256.empty() && adjust->basis.condition_sha256 == condition_in_force_sha256)
                VouchResultCondition(*adjust, condition_in_force_sha256);
        }
        ReplaceResultAdjust(std::move(adjust));
    }
    void ClearCaptureResult() {
        DropLiveOwed("result_cleared");
        capture_result_.reset();
        result_purpose_.reset();
        ReplaceResultAdjust(std::nullopt);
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
        // A one-camera capture only: the body that is shot (0 is CAM-A, 1 is CAM-B) and the word of the screen for that camera (its level
        // row at the press), which the sentences of the result use.
        int one_camera_target{-1};
        std::string camera_word;
        // A one-camera capture only: the placement of the two bodies at the press (#304). A press of the placement is refused while a capture
        // runs, so it is the placement the shot was taken in. It says only whether the result tells that the original stands as shot
        // (OneCameraResultOf); nothing that decides reads it.
        std::optional<a0::m2::experimental::RigPlacement> placement;
        // A one-camera capture only: a registered camera was missing when it was pressed, that is, the search at the start of Live View did
        // not find it (#460). Taken from the session's own word at the press, because the cameras are stopped, and no camera is said to be
        // missing, by the time the capture ends. False for every other purpose.
        bool had_absent_camera{false};
        // #426, the capture that borrows the open Live View sessions. Everything below stays as it starts in an Agent without the four
        // boundaries of it.
        // holding: the hold was asked and its answer is waited for (the wait of AdvanceCapture is then the wait for the paused workers).
        // hold_open: a hold or a loan is open in stage 2 and this capture has not begun its end; FinishCapture ends what is still open.
        // lent: the sessions were lent to the job (its take_loan answered true). worker_started: the worker of the job was launched.
        // closed_fallback: the capture is taken with Live View stopped and closed first although the boundaries are installed.
        bool holding{false};
        bool hold_open{false};
        bool lent{false};
        bool worker_started{false};
        bool closed_fallback{false};
        WpdAgentStillClock::time_point hold_began{};
        // The stop and close of Live View after a loan: begun when the worker says that its camera transaction is over or when the worker
        // has ended, whichever is seen first, then polled until it is decided (AdvanceLoanClose). The capture ends only when the worker
        // has ended and this is decided.
        enum class LoanEnd { None, Closing, Confirmed, Unconfirmed, LiveEnded };
        LoanEnd loan_end{LoanEnd::None};
        WpdAgentStillClock::time_point loan_close_deadline{};
        // The completion of a capture that lent while the close after its loan is not decided yet, and whether a worker made it.
        std::optional<WpdAgentStillCaptureCompletion> finished;
        bool finished_ran{false};
    };
    struct SettingsRead {
        WpdAgentV3SettingsStatus status{WpdAgentV3SettingsStatus::Unread};
        std::uint32_t serial{};
        std::string map_digest;
        std::optional<capture_stage_text::SettingsSummary> summary;
        std::optional<capture_stage_text::SettingsPairSummary> pair;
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

    // Both registered cameras run: the Live of the pair. The judgement of every press that needs both cameras (the capture of the pair, the
    // estimate button, the way back to automatic, the steps of the position, the move of both AF frames, the calibration, the settings and the
    // preparation of the recording destination) and of the state's `live` flag stays this one, so a session that runs on one camera (#460)
    // refuses all of them.
    static bool Live(const WpdAgentV2StatePayload& state) {
        return !state.cameras.empty() && std::ranges::all_of(state.cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Live;
        });
    }

    // The registered cameras that the search at the start of the running Live session did not find (#460), in the registered order. Empty while
    // no session runs, when both were found and for a stage 2 session that cannot say. The one place the session asks; the answer is the
    // stage 1 session's own.
    std::vector<std::string> AbsentAliases() {
        if constexpr (requires(Stage2Session& stage) { stage.AbsentAliases(); }) {
            return stage2_.AbsentAliases();
        } else {
            return {};
        }
    }
    bool OneCameraSession() { return !AbsentAliases().empty(); }

    // Every camera that was found runs, and at least one was found: the Live of a session that has a camera missing. With no camera missing
    // it is Live().
    static bool LivePresentOf(const WpdAgentV2StatePayload& state, const std::vector<std::string>& absent) {
        if (absent.empty()) return Live(state);
        bool found = false;
        for (const auto& camera : state.cameras) {
            if (std::ranges::find(absent, camera.alias) != absent.end()) continue;
            if (camera.state != WpdAgentCameraState::Live) return false;
            found = true;
        }
        return found;
    }
    bool LivePresent(const WpdAgentV2StatePayload& state) { return LivePresentOf(state, AbsentAliases()); }

    // The camera `alias` is not one that the search missed, runs, and every camera that was found runs (#460). With no camera missing it is
    // exactly Live(state), whatever the alias: the judgement of a two-camera session does not change by one byte. The AF, the move of one AF
    // frame and the capture of one camera are judged by it; everything that needs both cameras stays on Live().
    bool LiveFor(const WpdAgentV2StatePayload& state, std::string_view alias) {
        const auto absent = AbsentAliases();
        if (absent.empty()) return Live(state);
        const std::string name(alias);
        if (std::ranges::find(absent, name) != absent.end()) return false;
        const auto camera = std::ranges::find(state.cameras, name, &WpdAgentCameraStatus::alias);
        return camera != state.cameras.end() && camera->state == WpdAgentCameraState::Live && LivePresentOf(state, absent);
    }

    // A session that has a camera missing and runs on the one that was found: the case in which the sentence of a press that needs both says
    // that only one camera is there, rather than that Live does not run.
    bool OneCameraRunning(const WpdAgentV2StatePayload& state) {
        const auto absent = AbsentAliases();
        return !absent.empty() && LivePresentOf(state, absent);
    }

    // The sentence of the refusal `code` of a press that needs both cameras: in a session on one camera, liveNotRunning says the shared
    // sentence of that case (#460) and every other code its own.
    static std::string PairOnlyReason(Code code, bool one_camera) {
        return one_camera && code == Code::LiveNotRunning ? std::string(capture_stage_text::kOneCameraPressReasonText)
                                                          : std::string(wpd_agent_v3_session_detail::RefusalText(code));
    }

    // The camera sessions are closed: every camera is Stopped and stage 1 can prove no run, start, or uncertain close remains. That is not "StartLive
    // may be pressed" (#457): while the check of a hand step or the lanes of C of the session before still end, stage 2 refuses StartLive, yet
    // those hold no camera session, so the cameras stay closed. The work that opens a camera, writes into the settings folder or releases a hold
    // looks at this fact; the path that sends StartLive and the rows that recommend it look at StartLive's row. A stage 2 that cannot say
    // (LiveSessionsClosed) is judged by StartLive's row, as before. Called only inside the host lock (a tick or a press); the two reads then
    // cannot disagree except toward "not closed" (a start under way shows its cameras as Starting or Stopping).
    bool SessionsClosed(const WpdAgentV2StatePayload& state) {
        if (state.cameras.empty() || !std::ranges::all_of(state.cameras, [](const auto& camera) {
                return camera.state == WpdAgentCameraState::Stopped;
            })) return false;
        if constexpr (requires(Stage2Session& stage) { stage.LiveSessionsClosed(); }) {
            return stage2_.LiveSessionsClosed();
        } else {
            return std::ranges::any_of(state.presses, [](const auto& press) {
                return press.press == WpdAgentV2Press::StartLive && press.allowed;
            });
        }
    }

    static std::optional<Code> ReleaseAvailability(bool sessions_closed, const CameraHolds& holds) {
        if (!sessions_closed) return Code::LiveRunning;
        if (!holds.holds_readable) return Code::HoldRecordUnreadable;
        if (holds.holds.empty()) return Code::HoldNotFound;
        return std::nullopt;
    }

    // #466: whether a person may release a camera hold now. Releasing sends nothing to a camera and opens no session, so it needs only that no
    // work holds a camera, not that every camera session is closed. Two cases:
    //   1. The sessions are closed (SessionsClosed), as before.
    //   2. A camera has failed and none runs: every camera is Stopped or Failed (at least one Failed), no Live start, worker or close of stage 1
    //      is under way, stage 1 did not leave an unconfirmed close, and no focus press owns a camera. A Failed camera keeps StartLive refused
    //      until a StopLive acknowledgement (so LiveSessionsClosed is false then), and a person who has to release a hold before the next
    //      capture must not be stopped by that. A stage 2 session that cannot report its workers (no LiveWorkersIdle or LiveBlocked) cannot
    //      prove it, so the case does not apply to it.
    // A capture, a calibration step, a settings read or write, a recording destination preparation, a remake and an unconfirmed capture or
    // settings close are refused before this is asked (State and Press), or here (LiveRestartBlocked). Live that runs, starts or stops
    // is neither case and keeps the refusal of Live running.
    bool ReleaseSessionsClear(const WpdAgentV2StatePayload& state) {
        if (SessionsClosed(state)) return true;
        if (LiveRestartBlocked() || FocusBusy()) return false;
        if (state.cameras.empty()) return false;
        const bool any_failed = std::ranges::any_of(state.cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Failed;
        });
        const bool none_running = std::ranges::all_of(state.cameras, [](const auto& camera) {
            return camera.state == WpdAgentCameraState::Stopped || camera.state == WpdAgentCameraState::Failed;
        });
        if (!any_failed || !none_running) return false;
        if constexpr (kStage2ReportsSends) return stage2_.LiveWorkersIdle() && !stage2_.LiveBlocked();
        else return false;
    }

    std::optional<Code> ReturnRefusal(const WpdAgentV2StatePayload& state, const WpdAgentV3Placement& placement) const {
        if (!Live(state)) return Code::LiveNotRunning;
        if (placement.source != WpdAgentV3PlacementSource::Manual || !boundaries_.return_to_automatic)
            return Code::NoManualPosition;
        return std::nullopt;
    }

    // The row of "自動調整" and its press, outside a capture and a recording destination preparation (those refuse it first): Live must run
    // and its end must be confirmed, then an estimate must be one that can be asked for. Everything else is allowed, an estimate that is
    // asked for or runs, a hand step on its way, a position from the photos being drawn and a focus press included: the development
    // preview's button stays pressable then, takes the press and says what it came to.
    std::optional<Code> AutoAdjustRefusal(const WpdAgentV2StatePayload& state) {
        if (!Live(state) || capture_close_unconfirmed_) return Code::LiveNotRunning;
        if (!boundaries_.auto_adjust || !boundaries_.auto_adjust_available || !boundaries_.auto_adjust_available(stage2_))
            return Code::AutoAdjustUnavailable;
        return std::nullopt;
    }

    // An estimate from the Live View is asked for or runs (or its position waits to be drawn), as the position machine of the stage 2 session
    // says it. Never with a stage 2 session that has no machine.
    // A session that runs on one camera (#460) asks for and runs no estimate (the lane is stopped there), so an estimate that was asked for
    // before it stays kept for the next session of two cameras and holds nothing back here.
    bool EstimateAskedOrRunning() {
        if constexpr (requires(Stage2Session& stage) { stage.PlacementView(); }) {
            if (OneCameraSession()) return false;
            const auto view = stage2_.PlacementView();
            if (!view) return false;
            using Activity = std::remove_cvref_t<decltype(view->activity)>;
            return view->activity != Activity::idle;
        } else {
            return false;
        }
    }

    // The focus press and the estimate do not overlap (#437): while a focus press is reserved or runs on a camera, the stage 2 session gives
    // the estimate no pair of frames, so an estimate that is asked for waits (it is kept) until the press ends. Set on the host lock's
    // thread, read by the worker of the estimate. Only with the focus entrance and a stage 2 session that can hold the frames: the standard
    // build has no focus entrance, and nothing here runs there.
    void HoldEstimateForFocus(bool held) {
        if constexpr (requires(Stage2Session& stage) { stage.HoldEstimateFrames(true); }) {
            if (FocusConnected()) stage2_.HoldEstimateFrames(held);
        } else {
            (void)held;
        }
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

    bool FocusConnected() const {
        return boundaries_.focus_view && boundaries_.reserve_focus && boundaries_.focus_busy;
    }

    // The move of the AF frame is offered when its two entrances are given and the focus entrance is (its AF row and its busy state come
    // from the focus turn of each camera).
    bool AfAreaConnected() const {
        return FocusConnected() && boundaries_.af_area_answer && boundaries_.af_area_press;
    }

    // The move of both frames (#442) is offered when its two entrances are given and the move of the AF frame is.
    bool AfAreaJoinedConnected() const {
        return AfAreaConnected() && boundaries_.af_area_joined_answer && boundaries_.af_area_joined_press;
    }

    // The reason that holds every camera back from a move of the AF frame while it holds, in the order in which Press refuses: a recording
    // destination preparation, a capture, the calibration, the settings screen, Live that does not run, a settings write that is not
    // confirmed, an estimate that is asked for or runs. Empty when none holds (what is left is the camera's own: its picture, its mode, a
    // move that runs). A sentence that the pipe does not allow is replaced by the one of an estimate that runs.
    // In a session that runs on one camera (#460) the cameras that were found must run (the same as Live when none is missing), and the move
    // of both frames (`joined`) says the sentence of that case, since it needs both cameras. A camera that was not found says so in the
    // entrance's own row of that camera (BuildProductLiveAfAreaAnswer).
    std::string AfAreaHoldReason(const WpdAgentV2StatePayload& live, bool joined = false) {
        using Why = capture_stage_text::FocusReason;
        const auto said = [](Why why) { return std::string(capture_stage_text::DescribeFocusReason(why)); };
        std::string reason;
        if (PreparationBlocksControls()) reason = std::string(PreparationControlReason());
        else if (capture_) reason = said(Why::CaptureRunning);
        else if (RemakeRunning()) reason = result_adjust_text::RemakingReasonText();
        else if (const auto refusal = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::other)) reason = refusal->sentence;
        else if (SettingsBusy()) reason = boundaries_.settings_write.busy_text();
        else if (capture_close_unconfirmed_ || !LivePresent(live)) reason = said(Why::LiveStopped);
        else if (joined && OneCameraSession()) reason = std::string(capture_stage_text::kOneCameraPressReasonText);
        else if (SettingsWriteBlocked()) reason = said(Why::SettingsWriteUnconfirmed);
        else if (EstimateAskedOrRunning()) reason = said(Why::EstimateRunning);
        if (!reason.empty() && !IsWpdAgentV3DisplayText(reason)) reason = said(Why::EstimateRunning);
        return reason;
    }

    static const WpdAgentV3PressStatus& FocusAction(const WpdAgentV3FocusRow& row, WpdAgentV3Press press) {
        switch (press) {
        case WpdAgentV3Press::AutoFocus: return row.auto_focus;
        case WpdAgentV3Press::FocusNear: return row.focus_near;
        case WpdAgentV3Press::FocusFar: return row.focus_far;
        default: throw std::logic_error("invalid focus action");
        }
    }

    // `live_pair` is whether the cameras that are there run (all of them in a session of two cameras). `absent` is true for a camera that the
    // search at the start of Live did not find (#460): its row says so instead of saying that Live is stopped.
    WpdAgentV3FocusRow FocusRow(const WpdAgentCameraStatus& camera, bool live_pair, bool write_blocked, bool absent = false) {
        using Press = WpdAgentV3Press;
        WpdAgentV3FocusRow row;
        row.alias = camera.alias;
        if (FocusConnected()) row = boundaries_.focus_view(stage2_, camera.alias);
        if (row.alias != camera.alias) throw std::logic_error("focus state belongs to another camera");
        using Why = capture_stage_text::FocusReason;
        const auto said = [](Why why) { return std::string(capture_stage_text::DescribeFocusReason(why)); };
        std::string reason;
        if (capture_) reason = said(Why::CaptureRunning);
        else if (PreparationBlocksControls()) reason = std::string(PreparationControlReason());
        else if (RemakeRunning()) reason = result_adjust_text::RemakingReasonText();
        else if (absent) reason = std::string(capture_stage_text::kCameraNotFoundText);
        else if (capture_close_unconfirmed_ || !live_pair) reason = said(Why::LiveStopped);
        else if (write_blocked) reason = said(Why::SettingsWriteUnconfirmed);
        else if (!camera.frame_age_ms || *camera.frame_age_ms >= 2000U) reason = said(Why::WaitingForFrame);
        else if (!FocusConnected()) reason = said(Why::NotInThisBuild);
        // An estimate of the position from the Live View is asked for or runs: no focus press starts until it ends (#437; the other way, a
        // focus press holds the estimate's frames, HoldEstimateForFocus). Only in a build with the focus entrance.
        else if (EstimateAskedOrRunning()) reason = said(Why::EstimateRunning);
        if (!reason.empty()) {
            row.auto_focus = {Press::AutoFocus, false, reason};
            row.focus_near = {Press::FocusNear, false, reason};
            row.focus_far = {Press::FocusFar, false, reason};
        }
        return row;
    }

    // The sentence of the focus row of a camera whose press is reserved or runs ("AF 実行中…" or "ピント微調整中…"), or nothing when no
    // press owns a camera.
    std::optional<std::string> RunningFocusText(const WpdAgentV2StatePayload& state) {
        if (!FocusConnected() || !boundaries_.focus_busy(stage2_)) return std::nullopt;
        for (const auto& camera : state.cameras) {
            const auto row = boundaries_.focus_view(stage2_, camera.alias);
            if (row.status == WpdAgentV3FocusStatus::Running && !row.text.empty()) return row.text;
        }
        return std::nullopt;
    }

    bool SettingsWriteBlocked() const {
        try {
            // The record of an earlier write, or a read or a write of the settings screen that runs, or a block the screen holds.
            return SettingsRecordBlocks() || (boundaries_.settings_write.supported() && boundaries_.settings_write.holds_capture());
        } catch (...) {
            return true;
        }
    }

    // How long the answer to rigLayout may say the record of an earlier write as it was last read. Every other reader reads the record
    // afresh (and so renews what is kept), and a press of the placement is judged with a fresh read.
    static constexpr std::chrono::milliseconds kSettingsRecordViewAge{1000};

    // SettingsWriteBlocked for the answer to rigLayout, which the screen reads every 100 ms: the record of an earlier write (up to 16 MB) is
    // read only when the decision kept from the last read is older than kSettingsRecordViewAge. The block that the settings screen holds is in
    // memory and is read every time. While the settings screen reads or writes, nothing kept is used.
    bool SettingsWriteBlockedForView() const {
        try {
            if (SettingsBusy()) {
                settings_record_seen_.reset();
                return SettingsWriteBlocked();
            }
            bool record_blocks = false;
            const auto now = Now();
            if (settings_record_seen_ && settings_record_seen_->at <= now && now - settings_record_seen_->at < kSettingsRecordViewAge)
                record_blocks = settings_record_seen_->blocks;
            else record_blocks = SettingsRecordBlocks();
            return record_blocks || (boundaries_.settings_write.supported() && boundaries_.settings_write.holds_capture());
        } catch (...) {
            return true;
        }
    }

    // A fresh read of the record of an earlier write; the decision is kept with the time it was read (SettingsWriteBlockedForView). A read
    // that fails throws, and nothing is kept.
    bool SettingsRecordBlocks() const {
        settings_record_seen_.reset();
        const bool blocks = boundaries_.settings_write_hold().BlocksCapture();
        settings_record_seen_ = SettingsRecordSeen{blocks, Now()};
        return blocks;
    }

    bool SettingsBusy() const {
        return boundaries_.settings_write.supported() && boundaries_.settings_write.busy();
    }

    // The settings panel stands where the Live area was (the preview's SettingsPanelOpen).
    bool SettingsPanelOpen() const {
        return boundaries_.settings_write.supported() && boundaries_.settings_write.panel_open();
    }

    // The code a press other than CameraSettings is refused with while the settings screen reads or writes: the first of these that the
    // press may carry (the settings write hold for the presses that may say it, then that Live runs or does not run, then a capture).
    static Code SettingsBusyRefusal(WpdAgentV3Press press) {
        for (const auto code : {Code::SettingsWriteHold, Code::LiveRunning, Code::LiveNotRunning, Code::CaptureRunning})
            if (IsWpdAgentV3PressCodeOf(press, code)) return code;
        throw std::logic_error("a press has no refusal code");
    }

    // The conditions of the host that the settings screen needs (the shared D810SettingsHostConditions, which the Agent fills from its
    // session as the preview fills them from its window).
    WpdAgentSettingsWriteConditions SettingsConditions() {
        WpdAgentSettingsWriteConditions conditions;
        conditions.closing = settings_stopping_;
        // A recording destination preparation holds both cameras as a capture does, and every press of the settings screen is refused meanwhile
        // (PressCameraSettings): the screen is told the same, so that the control that closes its panel is not offered while it would be refused.
        conditions.capture_running = capture_.has_value() || PreparationBlocksControls() || RemakeRunning();
        conditions.capture_failed = LiveRestartBlocked();
        {
            // The words of the two columns of the panel (CAM-A, CAM-B): the place each stands in now. Today's placement leaves them empty, so the
            // panel keeps its own header.
            const auto placement = RigPlacementNow();
            if (!(placement == a0::m2::experimental::RigPlacement{})) {
                conditions.a_column_word = rig_layout_text::BodyColumnWord(placement, a0::m2::experimental::RigBody::cam_a);
                conditions.b_column_word = rig_layout_text::BodyColumnWord(placement, a0::m2::experimental::RigBody::cam_b);
            }
        }
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) return conditions;
        const bool closed = SessionsClosed(*live);
        conditions.live_stopped_and_closed = closed;
        conditions.shown = closed && !settings_stopping_;
        conditions.live_stoppable = Live(*live) && !LiveRestartBlocked();
        const bool focus_busy = FocusConnected() && boundaries_.focus_busy(stage2_);
        // An open calibration holds the cameras from the settings screen in every phase but idle (R0 §3.3: CameraSettings is a press that
        // holds the cameras).
        const bool calibrating = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::holds_cameras).has_value();
        conditions.ready = closed && !capture_ && !RemakeRunning() && !LiveRestartBlocked() && !PreparationBlocksControls() && !focus_busy && !calibrating &&
            !settings_stopping_ && boundaries_.settings_write.lifetime_permits(kWpdAgentStillCloseBudget);
        return conditions;
    }

    void AdvanceSettingsWrite() {
        if (!boundaries_.settings_write.supported()) return;
        boundaries_.settings_write.advance(SettingsConditions(), WpdAgentStillClock::now());
        // A camera of the settings screen that could not be closed: Live is not started again and the process ends keeping its lease.
        if (boundaries_.settings_write.close_failed()) settings_close_unconfirmed_ = true;
    }

    // The sentence of a row that is refused because a capture left a camera whose close was not confirmed: the StartLive row and the
    // release row say it in the same bytes (#466).
    static constexpr std::string_view kCloseUnconfirmedReason =
        "カメラが閉じたことを確認できませんでした。撮影用のアプリを閉じてください";

    // A capture or the settings screen left a camera whose close was not confirmed: Live does not start again.
    bool LiveRestartBlocked() const { return capture_close_unconfirmed_ || settings_close_unconfirmed_; }

    // The stage 1 session was not confirmed closed (its block): it refuses StartLive and StopLive for good. A stage 2 session that cannot say
    // (a test double without LiveBlocked) has no such block.
    bool Stage1LiveBlocked() {
        if constexpr (kStage2ReportsSends) return stage2_.LiveBlocked();
        else return false;
    }
    // No Live start, worker or close of stage 1 is under way. A stage 2 session that cannot say has none.
    bool Stage1WorkersIdle() {
        if constexpr (kStage2ReportsSends) return stage2_.LiveWorkersIdle();
        else return true;
    }
    // A focus press reserved or running owns a camera.
    bool FocusBusy() { return FocusConnected() && boundaries_.focus_busy(stage2_); }
    // A calibration shot waits to be taken, or the flow waits for the drawing or for its worker (it computes, writes or composes).
    bool CalibrationWorking() { return calibration_shot_.has_value() || (CalibrationConnected() && boundaries_.recalibration.advancing()); }

    void ClearSettingsView() {
        if (boundaries_.settings_write.supported()) boundaries_.settings_write.clear_view();
    }

    // Stage 2 still ends the session before (#457): its StartLive is refused until it has ended. A stage 2 that cannot say has no such wait.
    // Reads only, as the restart after a capture reads it.
    bool LiveStartWaitsForEnd() {
        if constexpr (requires(Stage2Session& stage) { stage.LiveStartWaitsForSessionEnd(); }) return stage2_.LiveStartWaitsForSessionEnd();
        else return false;
    }

    // Live of both cameras by the control of stage 2 that the Live buttons use (the screen asks for it; the press carries no id here).
    bool SendLive(WpdAgentV2Press press) {
        if (press == WpdAgentV2Press::StartLive && LiveRestartBlocked()) return false;
        WpdAgentV2Request forwarded;
        forwarded.operation = WpdAgentV2Operation::Press;
        forwarded.press = press;
        const bool taken = stage2_.Press(forwarded);
        if (taken && press == WpdAgentV2Press::StartLive) {
            ClearSettingsView();
            DropLiveOwed("live_started");
            NoteLiveStartSent();
        }
        return taken;
    }

    std::optional<Code> PressCameraSettings(const WpdAgentV3Request& request) {
        if (!SupportsCameraSettings()) throw std::runtime_error("camera settings are unavailable");
        // A recording destination preparation owns both cameras (or could not close them): the settings screen is not used meanwhile.
        if (PreparationBlocksControls()) return Code::LiveRunning;
        // The Agent has said that it sends nothing more to a camera (readSendsEnded): the settings screen does not open a camera again.
        if (sends_ended_) return Code::CaptureRunning;
        // A remake of the result's composite (#445): the settings screen waits for it.
        if (RemakeRunning()) return Code::CaptureRunning;
        // An open calibration refuses the settings screen with captureRunning. Only the code goes on the pipe: no field carries the
        // calibration's sentence, and the app shows the sentence of hello's refusal table for the code.
        if (const auto refusal = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::holds_cameras)) return refusal->code;
        const auto now = WpdAgentStillClock::now();
        auto conditions = SettingsConditions();
        // #465 B-4: closing the panel gives Live back only when stage 2 would take the start. While it still ends the session before (its
        // StartLive is refused and the Agent does not send it again by itself), the screen is told the cameras are not closed for this one press,
        // so that it answers as it does for a Live that stays stopped (its sentence names the way to start Live by hand) and asks for no start.
        // Only the close of the panel is given this: every other press, and the state, read "closed" as stage 1 says it.
        const bool live_start_waits = request.settings_action == WpdAgentV3CameraSettingsAction::ClosePanel && conditions.live_stopped_and_closed &&
            LiveStartWaitsForEnd();
        if (live_start_waits) conditions.live_stopped_and_closed = false;
        const auto result = boundaries_.settings_write.press(request, conditions, now);
        if (result.refusal) return result.refusal;
        if (live_start_waits) LogWpdCapture(boundaries_.capture_log, {{"settings_close_live_start", "withheld"}, {"reason", "previous-session-ending"}});
        // #458: a write of the cameras' settings was taken. The settings read before it no longer say what the cameras hold, so they are
        // forgotten; the next capture reads them again and its result says whether they match the approval.
        if (request.settings_action == WpdAgentV3CameraSettingsAction::ConfirmWrite) settings_ = {};
        if (result.live == WpdAgentSettingsWriteLive::StopLive) {
            if (SendLive(WpdAgentV2Press::StopLive)) boundaries_.settings_write.live_stop_taken(now);
        } else if (result.live == WpdAgentSettingsWriteLive::StartLive) {
            // A start that is not taken is never sent again by the Agent: a person's next press of the Live start is judged anew. The screen
            // asked for the start only after reading "closed" (above), so a refusal here is a change between the two reads; it is logged.
            if (!SendLive(WpdAgentV2Press::StartLive))
                LogWpdCapture(boundaries_.capture_log, {{"settings_close_live_start", "not_taken"}, {"reason", "refused"}});
        }
        return std::nullopt;
    }

    bool CaptureConnected() const {
        return boundaries_.capture_ready && boundaries_.freeze_capture && boundaries_.capture_lifetime_permits;
    }

    // ---- The placement of the two cameras (#463) ----
    // The placement now, as the stage 2 session says it (today's when it cannot say). Only the words and the picture read it.
    a0::m2::experimental::RigPlacement RigPlacementNow() {
        if constexpr (requires(Stage2Session& stage) { stage.RigView(); }) {
            try {
                return stage2_.RigView().placement;
            } catch (...) {}
        }
        return {};
    }

    // A calibration may have written a new revision of the condition (L-3): the view of the placement reads the condition again at its next
    // read, so its calibrated flag and its line follow without a start of Live. Nothing is started, stopped or sent; the lanes keep the
    // condition they draw with until the next start. Nothing with a stage 2 session that has no placement.
    void ForgetRigCondition() {
        if constexpr (requires(Stage2Session& stage) { stage.ForgetRigCondition(); }) {
            try {
                stage2_.ForgetRigCondition();
            } catch (...) {}
        }
    }

    // A position was kept as the calibration (#471): the view of the placement reads the condition again, and a Live View that runs draws
    // with the new revision from now on (the stage 2 session begins its lanes again, as at a change of the placement). While a capture runs
    // nothing of the live session is touched: the start of Live View after it reads the condition. Nothing is sent to a camera.
    void ReloadRigCondition() {
        if constexpr (requires(Stage2Session& stage) { stage.ReloadCondition(); }) {
            if (!capture_) {
                try {
                    stage2_.ReloadCondition();
                    return;
                } catch (...) {}
            }
        }
        ForgetRigCondition();
    }

    // The words that name CAM-A and CAM-B in the sentences of the settings: the place each stands in now ("左" or "右"). The sentences go
    // through the pipe, whose displayed sentences never name an alias (the state would be refused), so no alias is added. The order is the
    // order of the cameras, not of the sides.
    static std::array<std::string, 2> ColumnWords(const a0::m2::experimental::RigPlacement& placement) {
        namespace m2 = a0::m2::experimental;
        std::array<std::string, 2> words;
        for (std::size_t index = 0; index < words.size(); ++index)
            words[index] = std::string(rig_layout_text::SideInitial(m2::SideOf(placement, m2::RigBodyAtRegisteredIndex(index))));
        return words;
    }

    // The reason of a refused exchange or turn by the scene that refuses it (#464 M-7): the approved sentence 4 for a capture, a remake, a
    // calibration and the camera settings, a draft of its own for the others (a build without the parts of the calibration included, #464
    // M-5, and a close of a camera that was not confirmed, which no scene ends: #304). Never empty for a refusal.
    static std::string_view RigChangeRefusedReason(WpdAgentRigPressScene scene) noexcept {
        switch (scene) {
        case WpdAgentRigPressScene::result: return rig_layout_text::kChangeRefusedResultDraft;
        case WpdAgentRigPressScene::live: return rig_layout_text::kChangeRefusedLiveDraft;
        case WpdAgentRigPressScene::alignment: return rig_layout_text::kChangeRefusedAlignmentDraft;
        case WpdAgentRigPressScene::alignment_until_live: return rig_layout_text::kChangeRefusedAlignmentUntilLiveDraft;
        case WpdAgentRigPressScene::focus: return rig_layout_text::kChangeRefusedFocusDraft;
        case WpdAgentRigPressScene::build_without_parts: return rig_layout_text::kChangeRefusedNoPartsDraft;
        case WpdAgentRigPressScene::close_unconfirmed: return rig_layout_text::kChangeRefusedCloseUnconfirmedDraft;
        case WpdAgentRigPressScene::none:
        case WpdAgentRigPressScene::capture_calibration_settings: break;
        }
        return rig_layout_text::kChangeRefusedReason;
    }

    // An estimate that was asked for is only kept for the next start of Live (#304): it waits (requested, no worker computes it), Live was
    // stopped, its camera sessions are closed and the session before has ended, so it cannot run until a person starts Live again. The next
    // session asks for it again with the condition of the placement then (a change of the placement makes it ask anew), so a press of the
    // placement does not disturb it. An estimate that is computed is not only kept: it ends by itself. False with a stage 2 session that
    // cannot say these (the estimate is then held as running, as before).
    bool EstimateOnlyKept() {
        if constexpr (requires(Stage2Session& stage) {
                          stage.PlacementView();
                          stage.LiveSessionsClosed();
                          stage.LiveStartWaitsForSessionEnd();
                      }) {
            const auto view = stage2_.PlacementView();
            if (!view) return false;
            using Activity = std::remove_cvref_t<decltype(view->activity)>;
            return view->activity == Activity::requested && stage2_.LiveSessionsClosed() && !stage2_.LiveStartWaitsForSessionEnd();
        } else {
            return false;
        }
    }

    // Whether what holds the alignment can end only with a new start of Live View (#304): the camera sessions are closed (stage 1 would take a
    // StartLive) and the session before has ended (no check of a hand step runs and no lane of C has still to end), so nothing that ends by
    // itself is left, and what remains of the alignment is a hand step that waits to be drawn or presses that wait for it. The next start of
    // Live View drops them. An estimate that is being computed (it ends by itself) is not counted. Reads only. False with a stage 2 session
    // that cannot say these.
    bool AlignmentWaitsForLive() {
        if constexpr (requires(Stage2Session& stage) {
                          stage.PlacementView();
                          stage.LiveSessionsClosed();
                          stage.LiveStartWaitsForSessionEnd();
                      }) {
            if (!stage2_.LiveSessionsClosed() || stage2_.LiveStartWaitsForSessionEnd()) return false;
            const auto view = stage2_.PlacementView();
            using Activity = std::remove_cvref_t<decltype(view->activity)>;
            return !(view && view->activity == Activity::estimating);
        } else {
            return false;
        }
    }

    // Whether the start or the stop of Live View is under way. From the states of the cameras alone when the stage 2 session gives them
    // (LiveCameraStates: the cameras of its State, without the rest that State builds); from its State otherwise.
    bool LiveChanging() {
        const auto changing = [](WpdAgentCameraState state) {
            return state == WpdAgentCameraState::Starting || state == WpdAgentCameraState::Stopping;
        };
        if constexpr (requires(Stage2Session& stage) { stage.LiveCameraStates(); }) {
            return std::ranges::any_of(stage2_.LiveCameraStates(), changing);
        } else {
            const auto base = stage2_.State();
            if (const auto* live = std::get_if<WpdAgentV2StatePayload>(&base))
                return std::ranges::any_of(live->cameras, [&](const auto& camera) { return changing(camera.state); });
            return false;
        }
    }

    // Which read of the record of an earlier write the facts take: a fresh one (a press), or the one kept for the answer to rigLayout.
    enum class RigFactsFor { press, view };

    // The facts that the press of the placement is judged by (wpd_agent_rig_layout_press.hpp). Reads only: nothing is sent or changed.
    WpdAgentRigPressFacts RigPressFacts(RigFactsFor purpose) {
        WpdAgentRigPressFacts facts;
        // #464 M-5: the maker of the condition of a placement comes with the boundary of the calibration, and the main gives the same parts to
        // the stage 2 session (InstallAgentRigLayout). Without it a press would leave no joined picture: it is refused, and nothing is sent.
        facts.parts_missing = !static_cast<bool>(boundaries_.recalibration.rig_layout.provisional);
        facts.preparing = PreparationBlocksControls();
        facts.capturing = capture_.has_value() || capture_close_unconfirmed_;
        facts.remake_running = RemakeRunning();
        facts.calibration_open = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::holds_cameras).has_value();
        facts.estimate_busy = EstimateAskedOrRunning() && !EstimateOnlyKept();
        if constexpr (requires(Stage2Session& stage) { stage.HandBusy(); }) facts.estimate_busy = facts.estimate_busy || stage2_.HandBusy();
        facts.alignment_waits_for_live = facts.estimate_busy && AlignmentWaitsForLive();
        facts.focus_busy = FocusBusy();
        facts.result_open = capture_result_.has_value();
        facts.settings_busy = SettingsBusy() || (purpose == RigFactsFor::view ? SettingsWriteBlockedForView() : SettingsWriteBlocked());
        // A close that was not confirmed after a capture, the settings screen or the preparation of the recording destination: it ends only with
        // this camera agent (#304), so the reason is the sentence of a close that was not confirmed and not that of a capture that is under way.
        facts.close_unconfirmed = LiveRestartBlocked() || preparation_close_unconfirmed_;
        facts.live_changing = LiveChanging();
        return facts;
    }

public:
    bool SupportsRigLayout() const noexcept {
        if constexpr (requires(Stage2Session& stage) {
                          stage.RigView();
                          stage.ChangeRigLayout(std::declval<const a0::m2::experimental::RigPlacement&>());
                      }) return true;
        else return false;
    }
    // The turns of one body or of both (stage 2 of #463) are offered with the placement itself and judged as the exchange of the sides is.
    bool SupportsRigLayoutTurn() const noexcept { return SupportsRigLayout(); }

    WpdAgentV3RigLayout RigLayout() {
        if (!SupportsRigLayout()) throw std::runtime_error("the placement of the cameras is unavailable");
        WpdAgentV3RigLayout layout;
        if constexpr (requires(Stage2Session& stage) { stage.RigView(); }) {
            namespace m2 = a0::m2::experimental;
            const auto view = stage2_.RigView();
            layout.rig_layout_serial = static_cast<std::uint32_t>(std::min<std::uint64_t>(view.serial, kWpdAgentV3MaxCounter));
            const auto fill = [&](WpdAgentV3RigLayoutSide& side, m2::RigSide place) {
                side.camera = std::string(m2::AliasAt(view.placement, place));
                side.quarter_turns = static_cast<std::uint32_t>(m2::TurnsAt(view.placement, place).Count());
                side.heading = rig_layout_text::HeadingOf(place, side.camera);
            };
            fill(layout.left, m2::RigSide::left);
            fill(layout.right, m2::RigSide::right);
            layout.calibrated = view.calibrated;
            if (!view.calibrated) {
                if (!view.uncovered) {
                    layout.line = std::string(rig_layout_text::kNotCalibratedLine);
                } else if (static_cast<bool>(boundaries_.recalibration.rig_layout.provisional)) {
                    // No composite can be made for the placement in force. The stage 2 session says `uncovered` only after it read the
                    // condition of the settings folder and found the placement in force to be another one than the condition's own, so a
                    // calibration for another placement stands behind it; putting the placement back to that one makes it `calibrated` (the
                    // condition is read as it is, no condition is made). The line says how: sentence 2, then the way back. A build that
                    // has no parts of the calibration refuses every press of the placement, so it does not say that the buttons bring it back.
                    layout.line = rig_layout_text::CannotDrawLineWithRestore();
                } else {
                    layout.line = std::string(rig_layout_text::kCannotDrawLine);
                }
            }
            // While the record could not be read nothing is written (ChangeRigLayout of stage 2), so a press taken in this run leaves the note of a
            // write that failed: sentence 5 is then followed by the draft that the placement now is not kept (#464 M-2).
            if (view.record_unreadable)
                layout.record_note = rig_record_note_.empty() ? std::string(rig_layout_text::kRecordUnreadableNote)
                                                              : rig_layout_text::RecordUnreadableNoteAfterPress();
            else layout.record_note = rig_record_note_;
            // The screen reads this every 100 ms: the record of an earlier write is said as last read, for up to kSettingsRecordViewAge.
            const auto facts = RigPressFacts(RigFactsFor::view);
            const bool allowed = RigLayoutChangeAllowed(facts);
            layout.swap_sides.allowed = allowed;
            if (!allowed) layout.swap_sides.reason = std::string(RigChangeRefusedReason(RigLayoutPressScene(facts)));
            // A turn is taken exactly when an exchange is, and is refused with the same sentence.
            if (SupportsRigLayoutTurn()) layout.turn = layout.swap_sides;
        }
        return layout;
    }

private:
    // The placement that a press of the placement asks for, from the placement now: the sides exchanged (SwapSides), the named body turned by
    // a quarter turn (TurnCamera), or both turned (TurnBoth). The body of a TurnCamera is the alias the reader checked against hello; empty
    // for anything else. Reads nothing and changes nothing.
    static std::optional<a0::m2::experimental::RigPlacement> PlacementAskedFor(
        const WpdAgentV3Request& request, const a0::m2::experimental::RigPlacement& placement) {
        namespace m2 = a0::m2::experimental;
        const m2::TurnDirection direction = request.turn_direction == WpdAgentV3TurnDirection::Counterclockwise
                                                ? m2::TurnDirection::counterclockwise
                                                : m2::TurnDirection::clockwise;
        if (request.press == WpdAgentV3Press::SwapSides) return m2::SwapSides(placement);
        if (request.press == WpdAgentV3Press::TurnBoth) return m2::TurnBoth(placement, direction);
        if (request.press == WpdAgentV3Press::TurnCamera) {
            const auto body = m2::RigBodyOfAlias(request.camera_alias);
            if (!body) return std::nullopt;
            return m2::TurnCamera(placement, *body, direction);
        }
        return std::nullopt;
    }

    // The presses that exchange the two sides or turn one body or both, judged by wpd_agent_rig_layout_press.hpp: a refusal is a code, never
    // an exception. A press that is taken changes the placement in the stage 2 session (the record, the serial, the lanes) and sends nothing
    // to a camera.
    std::optional<Code> PressRigLayout(const WpdAgentV3Request& request) {
        if constexpr (requires(Stage2Session& stage) {
                          stage.RigView();
                          stage.ChangeRigLayout(std::declval<const a0::m2::experimental::RigPlacement&>());
                      }) {
            auto facts = RigPressFacts(RigFactsFor::press);
            const auto view = stage2_.RigView();
            facts.seen_serial = request.seen_rig_layout_serial;
            facts.serial = view.serial;
            switch (DecideRigLayoutPress(facts)) {
            case WpdAgentRigPressDecision::CaptureRunning: return Code::CaptureRunning;
            case WpdAgentRigPressDecision::SettingsWriteHold: return Code::SettingsWriteHold;
            case WpdAgentRigPressDecision::SeenSerialChanged: return Code::SeenSerialChanged;
            case WpdAgentRigPressDecision::Accept: break;
            }
            // The reader admits only the aliases of hello, so a TurnCamera always names a body; a press with none is refused by its code.
            const auto next = PlacementAskedFor(request, view.placement);
            if (!next) return Code::CaptureRunning;
            const auto change = stage2_.ChangeRigLayout(*next);
            if (!change.saved) rig_record_note_ = std::string(rig_layout_text::kRecordWriteFailedDraft);
            else rig_record_note_.clear();
            return std::nullopt;
        } else {
            return Code::CaptureRunning;
        }
    }

    // ---- The one-button recalibration (#351, #439). Every path below is closed in an Agent whose boundary is empty. ----
    bool CalibrationConnected() const noexcept { return boundaries_.recalibration.supported(); }

    // The kind of a press for the calibration (R0 §3.3), in one switch with no default: a press added later is given its kind here on purpose.
    static WpdAgentRecalibrationPressKind CalibrationKindOf(WpdAgentV3Press press) {
        using Kind = WpdAgentRecalibrationPressKind;
        switch (press) {
        case WpdAgentV3Press::StopLive: return Kind::stop_live;
        case WpdAgentV3Press::CameraSettings:
        case WpdAgentV3Press::PrepareRecordingDestination:
        // The placement of the cameras is changed in no phase of a calibration: the kind that an open calibration always refuses.
        case WpdAgentV3Press::SwapSides:
        case WpdAgentV3Press::TurnCamera:
        case WpdAgentV3Press::TurnBoth: return Kind::holds_cameras;
        case WpdAgentV3Press::StartLive:
        case WpdAgentV3Press::StepPosition:
        case WpdAgentV3Press::CapturePair:
        case WpdAgentV3Press::ReturnToAutomatic:
        case WpdAgentV3Press::ReleaseCameraHold:
        case WpdAgentV3Press::ApproveCaptureSettings:
        case WpdAgentV3Press::AutoFocus:
        case WpdAgentV3Press::FocusNear:
        case WpdAgentV3Press::FocusFar:
        case WpdAgentV3Press::AutoAdjust:
        case WpdAgentV3Press::MoveAfArea:
        case WpdAgentV3Press::MoveAfAreaJoined:
        case WpdAgentV3Press::Recalibration:
        case WpdAgentV3Press::CaptureOne:
        case WpdAgentV3Press::AdjustResult:
        case WpdAgentV3Press::DismissResult: return Kind::other;
        }
        return Kind::other;
    }

    // The calibration's refusal of a press of `kind`, with a sentence that is never empty. Empty: an Agent without the recalibration, an
    // idle flow, or a press that the flow leaves to its own rules.
    std::optional<WpdAgentRecalibrationRefusal> CalibrationRefusalFor(WpdAgentRecalibrationPressKind kind) {
        if (!CalibrationConnected()) return std::nullopt;
        auto refusal = boundaries_.recalibration.other_press(kind);
        if (refusal && refusal->sentence.empty()) refusal->sentence = std::string(wpd_agent_v3_session_detail::RefusalText(refusal->code));
        return refusal;
    }

    // The flow holds the cameras' place: it composes, computes, waits for a decision or writes.
    bool CalibrationHoldsLive() { return CalibrationConnected() && boundaries_.recalibration.holds_live(); }

    // The refusal that every press but StopLive and the capture say while the flow holds the cameras' place. The sentence is the
    // calibration's. The code of the capture is the one the holds ask for first (Check 4 of CheckWpdAgentV3State): holdRecordUnreadable
    // when the holds cannot be read, cameraHold when a hold is up, else the calibration's own. While the desk composes, the capture is
    // shown as running and no hold is listed, so the calibration's own code stays.
    std::optional<WpdAgentRecalibrationRefusal> CalibrationHoldRefusal(const CameraHolds& holds) {
        if (!CalibrationHoldsLive()) return std::nullopt;
        auto refusal = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::other);
        if (!refusal) refusal = WpdAgentRecalibrationRefusal{Code::CaptureRunning,
            std::string(wpd_agent_v3_session_detail::RefusalText(Code::CaptureRunning))};
        if (!boundaries_.recalibration.composing()) {
            if (!holds.holds_readable) refusal->code = Code::HoldRecordUnreadable;
            else if (!holds.holds.empty()) refusal->code = Code::CameraHold;
        }
        return refusal;
    }

    // What the session gives the calibration: the facts of the flow (CalibrationFacts), the condition that the live session read and the
    // position it draws with. Without a condition drawn there is no revision in force for the screen.
    WpdAgentRecalibrationSessionFacts RecalibrationFacts() {
        WpdAgentRecalibrationSessionFacts facts;
        facts.stage3 = CalibrationFacts();
        // Live View is stopped only because its start is kept for the result on the screen (#449), and opening the calibration from that
        // result sends the start (PressRecalibration). So while the start can be sent, the flow is offered as it is when Live View runs; when
        // it cannot (a hold, a settings screen, a preparation, a capture that is not over) the facts are the real ones and `open` is refused.
        // A flow that is already open is asked with its real facts too: only an idle flow can be opened, so nothing but `open` needs these.
        // Not for a start that is kept after a capture of a session on one camera (#460): the start is sent whether or not the other camera
        // is found again, and may bring Live View back on one camera only, so the open would be offered as a Live View of both that does
        // not run. The facts are then the real ones, and `open` is refused with the code of a Live View that does not run.
        if (OwedLiveUsable(false) && !live_owed_one_camera_ && !facts.stage3.hold_record_unreadable && !facts.stage3.camera_hold) {
            facts.stage3.live_running = true;
            facts.stage3.composite_ready = true;
        }
        if constexpr (requires(Stage2Session& stage) { stage.ConditionInForce(); }) {
            try {
                const auto condition = stage2_.ConditionInForce();
                if (condition && condition->Read()) {
                    // The condition that the session draws with (a provisional one when the placement is not the condition's): the shots of a
                    // calibration name the same SHA-256 (the frozen view's), and the flow compares the two. N's own SHA-256 when the placement
                    // is N's.
                    facts.condition_sha256 = condition->source.loaded_v3 ? condition->source.loaded_v3->file_sha256 : condition->sha256;
                    if (condition->source.loaded_v3) {
                        const auto sequence = condition->source.loaded_v3->condition.revision.sequence;
                        if (sequence >= 1 && sequence <= kWpdAgentV3MaxSequence) facts.sequence_in_force = static_cast<std::uint32_t>(sequence);
                    }
                } else if (condition && condition->LayoutUncovered() && !condition->sha256.empty()) {
                    // The condition on disk cannot be drawn at the placement in force. Its SHA-256 (still N's) lets the calibration start: the
                    // job makes the condition of this placement again from the two photographs. No revision is "in force" for the screen.
                    facts.uncovered_condition_sha256 = condition->sha256;
                }
            } catch (...) {
                facts.condition_sha256.clear();
                facts.uncovered_condition_sha256.clear();
                facts.sequence_in_force.reset();
            }
        }
        const auto base = stage2_.State();
        if (const auto* live = std::get_if<WpdAgentV2StatePayload>(&base)) {
            const auto placement = CurrentPlacement(*live);
            facts.position_set_by_hand = placement.source == WpdAgentV3PlacementSource::Manual;
            if (placement.source == WpdAgentV3PlacementSource::None) facts.sequence_in_force.reset();
        }
        // The placement in force, for the rows of the way in only (a warning before the shots; nothing is refused by it).
        if constexpr (requires(Stage2Session& stage) { stage.RigView(); }) facts.placement = RigPlacementNow();
        return facts;
    }

    // The SHA-256 of the condition v3 that the live session draws with now (empty: no condition was read, or the one read is not a v3 one). The
    // frozen view of a pair capture holds a copy of the same condition (FreezeStillView), taken under the same lock just before, so a composite
    // is made with this condition and its calibration mark is this condition's mark.
    std::string DrawnConditionSha256() {
        if constexpr (requires(Stage2Session& stage) { stage.ConditionInForce(); }) {
            try {
                const auto condition = stage2_.ConditionInForce();
                // The condition that is drawn (the provisional one when the placement is not the condition's), which is what a mark, a
                // result and a calibration shot of this session name: N's own SHA-256 only when the placement is N's.
                if (condition && condition->Read() && condition->source.loaded_v3) return condition->source.loaded_v3->file_sha256;
            } catch (...) {}
        }
        return {};
    }

    // A Recalibration press. The prefix first (R0 §3.2, §4.2-6): a recording destination preparation and a pair capture refuse it with
    // captureRunning, a settings screen that reads or writes with settingsWriteHold; then the flow. A shot that the flow asks for is begun
    // through BeginCalibrationCapture (the gate, holds, settings check and deadline of a pair capture).
    std::optional<Code> PressRecalibration(const WpdAgentV3Request& request) {
        if (!CalibrationConnected()) throw std::runtime_error("the calibration is unavailable");
        if (PreparationBlocksControls()) return Code::CaptureRunning;
        // The Agent has said that it sends nothing more to a camera (readSendsEnded): no flow of the calibration begins or goes on from here.
        if (sends_ended_) return Code::CaptureRunning;
        if (capture_ && !IsCalibrationCapture(capture_->purpose)) return Code::CaptureRunning;
        // A remake of the result's composite (#445): every action of the calibration waits for it.
        if (RemakeRunning()) return Code::CaptureRunning;
        if (SettingsBusy()) return Code::SettingsWriteHold;
        const auto end = boundaries_.recalibration.press(request, RecalibrationFacts(),
            [this](WpdAgentCapturePurpose purpose) { return BeginCalibrationCapture(purpose); });
        // A press never writes a revision (the commit runs on the worker of the calibration and ends in AdvanceCalibration), so the condition
        // that was read is kept: an abandoned flow does not make the view read it again.
        if (end.resume_live) (void)ResumeLiveOnce();
        // The calibration was opened from the result on the screen: the start of Live View that was kept for it is sent now, once (#449).
        if (!end.refusal && request.recalibration_action == WpdAgentV3RecalibrationAction::Open) UseLiveOwed("calibration_open", true);
        return end.refusal;
    }

    // A DismissResult press (#449): a person put the result on the screen away with the retake button. The press is always taken and never
    // refused with a code; what it does is the Agent's alone. When the start of Live View that was kept is for this very result, it is sent
    // now, once (UseLiveOwed: erased first, sent only when nothing blocks it). Otherwise (nothing was kept, or it is for another result)
    // nothing is sent. In both cases a press for the result that is shown changes two marks in memory and nothing else: the mark of the
    // position machine (a result of a pair capture only) and the run that was put away. It touches no result, record, photograph,
    // condition, hold or calibration mark.
    std::optional<Code> PressDismissResult(const WpdAgentV3Request& request) {
        if (!SupportsResultDismiss()) throw std::runtime_error("the put-away of the result is unavailable");
        // The result of a pair capture that is put away (#453): the position machine takes a mark, so that the capture rows can advise a new
        // [自動調整] while nothing has happened to the position since. A mark only: no estimate is asked for and no position moves. A result of
        // one camera or of a calibration, or a press for a result that is not the one shown, marks nothing.
        if (capture_result_ && capture_result_->run_id == request.dismiss_run_id && !capture_result_->one_camera &&
            result_purpose_.value_or(WpdAgentCapturePurpose::pair) == WpdAgentCapturePurpose::pair) {
            MarkPlacementResultClosed();
        }
        // The result that is shown was put away (#453): from now on the row of the stopped live view is said as it is before the first capture.
        // Only the run is remembered; a later result has another run, so nothing has to be taken off.
        if (capture_result_ && capture_result_->run_id == request.dismiss_run_id) result_put_away_run_ = capture_result_->run_id;
        if (!live_owed_run_ || *live_owed_run_ != request.dismiss_run_id) {
            LogWpdCapture(boundaries_.capture_log, {{"live_restart", "none"}, {"reason", live_owed_run_ ? "other_result" : "nothing_kept"}});
            return std::nullopt;
        }
        UseLiveOwed("dismissed", false);
        return std::nullopt;
    }

    // From Tick: the end of a calibration shot goes to the flow; then, while the flow waits for the drawing or for its worker, its tick. A
    // composite of the drawing's pair is shown as the capture's result (status ended) with its seamView answer. The verified report of that
    // composite is never given to the live view (ShouldApplyVerifiedReview: a pair capture only).
    void AdvanceCalibration() {
        if (!CalibrationConnected()) return;
        if (auto shot = TakeCalibrationShot()) {
            auto rows = std::move(calibration_shot_rows_);
            calibration_shot_rows_.clear();
            if (boundaries_.recalibration.shot_ended(std::move(*shot), std::move(rows), RecalibrationFacts())) (void)ResumeLiveOnce();
        }
        if (capture_ || !boundaries_.recalibration.advancing()) return;
        auto tick = boundaries_.recalibration.advance(RecalibrationFacts());
        const bool composed = tick.composed.has_value();
        // A revision of the condition was written (or may have been placed by a commit that stopped after its write began, #304): the view
        // of the placement reads the condition again. Only then: a flow that is abandoned or refused, or that composes without a write,
        // keeps the condition that was read. A write comes to the session in this tick only (a press never writes), and before Live View is
        // resumed or kept, so that a start that follows reads the condition anyway.
        if (tick.condition_written) ForgetRigCondition();
        if (tick.composed)
            ShowCalibrationResult(std::move(*tick.composed), tick.composed_purpose, std::move(tick.seam_view), std::move(tick.remake),
                std::move(tick.condition_in_force_sha256));
        if (tick.resume_live) {
            // A composite that is shown as a result keeps the start of Live View for when that result is put away (#449). A resume that comes
            // with no composite (an abort, a pair that could not be composed) starts Live View now, as before.
            if (composed && KeepLiveForResult()) HoldLiveForResult();
            else (void)ResumeLiveOnce();
        }
    }

    // Which capture is asked about. A pair capture composes the two bodies, so it waits for the composite to be drawn at the present
    // position; a capture of one camera composes nothing and does not wait for it (the development window's buttons of one camera do not
    // look at the composite either). Every other refusal is the same for the two.
    enum class CaptureKind { pair, one_camera };

    // The drawn view can be frozen now (true when no condition is drawn, and for a session whose capture is not connected). For a capture
    // of one camera: the bodies can be frozen now (the composite is not asked about).
    bool CaptureReady(const WpdAgentV2StatePayload& state, const WpdAgentV3Placement& placement, bool live, CaptureKind kind) {
        switch (kind) {
        case CaptureKind::pair: {
            // A composite that is not drawn waits for the capture, except when the condition is read and C is decided not to be drawn at the
            // size of the frames: the capture then goes on without it, as in the development window (a session without the question keeps
            // waiting). The freeze (boundaries_.capture_ready) still asks the stage 2 session about the cameras and the frames.
            bool undrawable_by_condition = false;
            if constexpr (requires(Stage2Session& stage) { stage.CompositeUndrawableByCondition(); })
                undrawable_by_condition = stage2_.CompositeUndrawableByCondition();
            const bool composite_ready = placement.source == WpdAgentV3PlacementSource::None ||
                state.composite.status != WpdAgentV2CompositeStatus::Unavailable || undrawable_by_condition;
            return composite_ready && (!CaptureConnected() || (live && boundaries_.capture_lifetime_permits() &&
                boundaries_.capture_ready(stage2_)));
        }
        case CaptureKind::one_camera:
            return !CaptureConnected() || (live && boundaries_.capture_lifetime_permits() && OneCameraFreezeReady());
        }
        throw std::logic_error("unknown kind of capture");
    }

    bool OneCameraFreezeReady() {
        return boundaries_.capture_ready_one_camera ? boundaries_.capture_ready_one_camera(stage2_) : boundaries_.capture_ready(stage2_);
    }

    // The refusal of a capture button now and the sentence that says it: the sentence of the CapturePair row and of `capture.allowed` of the
    // state, which a capture of one camera says for the same refusal.
    struct CaptureSay {
        std::optional<Code> refusal;
        std::string reason;
    };

    CaptureSay CaptureSayOf(const WpdAgentV2StatePayload& state, const CameraHolds& holds, const WpdAgentV3Placement& placement,
        CaptureKind kind) {
        using namespace wpd_agent_v3_session_detail;
        CaptureSay say;
        say.refusal = CaptureRefusal(state, holds, placement.serial, placement, kind);
        // The room on the disk is judged last (#469): every other reason is said before it, and it is the reason only when nothing else holds
        // the capture back. Its code is that of a composite that is not ready, so its sentence is given here and not looked up from the code.
        if (!say.refusal && CaptureRoomNow(RoomRead::for_view).room == CaptureRoom::full) {
            say.refusal = Code::CompositeNotReady;
            say.reason = std::string(capture_stage_text::kStorageFullReasonText);
            return say;
        }
        say.reason = std::string(say.refusal == Code::LiveNotRunning
            ? StateReason(text::StateReason::LiveRequiredForCapture)
            : say.refusal ? RefusalText(*say.refusal) : std::string_view{});
        // A focus press that is reserved or runs keeps the capture away with compositeNotReady (CapturePair has no code of its own for
        // it). The reason then says what runs, in the sentence of the focus row ("AF 実行中…", "ピント微調整中…").
        if (say.refusal == Code::CompositeNotReady) {
            if (const auto running = RunningFocusText(state)) say.reason = *running;
        }
        // A remake of the result's composite (#445) keeps the capture away with captureRunning; the reason says what runs.
        if (say.refusal == Code::CaptureRunning && RemakeRunning()) say.reason = result_adjust_text::RemakingReasonText();
        // A session that runs on one camera (#460) cannot make the composite of the pair: the refusal of the capture of the pair is
        // compositeNotReady (CaptureRefusal) and the reason says that only one camera is there, not that the composite waits.
        if (kind == CaptureKind::pair && say.refusal == Code::CompositeNotReady && OneCameraRunning(state))
            say.reason = std::string(capture_stage_text::kOneCameraPressReasonText);
        return say;
    }

    // Whether a press of CaptureOne would be taken now, with the code and the sentence. Built from CaptureRefusal with the kind one_camera
    // (the function that Press calls for the press) and from the calibration's hold, as `capture.allowed` of the state is for a pair capture.
    WpdAgentV3CaptureAllowed CaptureOneVerdict() {
        // A remake of the result's composite (#445): the capture of one camera waits for it, as Press says.
        if (!capture_ && RemakeRunning()) return {false, std::optional<Code>{Code::CaptureRunning}, result_adjust_text::RemakingReasonText()};
        const auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) throw std::runtime_error("camera state cannot be read");
        const auto holds = capture_ ? CameraHolds{.holds_readable = true}
            : ReadCameraHolds(holds_, holds_location_, RegisteredAliases(), MapDigest());
        const auto say = CaptureSayOf(*live, holds, CurrentPlacement(*live), CaptureKind::one_camera);
        const auto calibration_hold = capture_ ? std::optional<WpdAgentRecalibrationRefusal>{} : CalibrationHoldRefusal(holds);
        if (calibration_hold) return {false, std::optional<Code>{calibration_hold->code}, calibration_hold->sentence};
        return {!say.refusal, say.refusal, say.reason};
    }

    // ---- The room on the disk (#469) ----
    enum class RoomRead {
        for_view,    // the state: what was read last, for up to kCaptureRoomViewAge
        for_press,   // a press or a capture that ended: read now
    };
    // The state is asked for many times in a second; the disk is asked once in this time for it.
    static constexpr std::chrono::milliseconds kCaptureRoomViewAge{1000};

    CaptureRoomSeen CaptureRoomNow(RoomRead read) noexcept {
        if (!boundaries_.capture_room) return {};
        try {
            const auto now = Now();
            if (read == RoomRead::for_view && capture_room_seen_ && now >= capture_room_seen_->at &&
                now - capture_room_seen_->at < kCaptureRoomViewAge)
                return capture_room_seen_->seen;
            const auto seen = JudgeCaptureRoom(boundaries_.capture_room());
            capture_room_seen_ = CaptureRoomRead{seen, now};
            return seen;
        } catch (...) {
            capture_room_seen_.reset();
            return JudgeCaptureRoom(std::nullopt);
        }
    }

    // Asked by every press that begins a capture, after CaptureRefusal let it pass and right before BeginCapture. True: the disk is known to
    // have no room for one pair, so the press is refused here, before a run id, a freeze, a hold, a stop of Live View or a change of the result
    // before. Otherwise the capture goes on; little room, or a number that cannot be read, is said once in the log for the press.
    bool CaptureRoomRefusesPress() noexcept {
        const auto seen = CaptureRoomNow(RoomRead::for_press);
        switch (seen.room) {
        case CaptureRoom::not_asked:
        case CaptureRoom::enough: return false;
        case CaptureRoom::full:
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "pc_storage_full"}});
            return true;
        case CaptureRoom::low:
            // The number of pairs that are left is not written: it is a measured value of this PC, and the log holds none.
            LogWpdCapture(boundaries_.capture_log, {{"stage", "room"}, {"outcome", "low"}});
            return false;
        case CaptureRoom::unknown:
            LogWpdCapture(boundaries_.capture_log, {{"stage", "room"}, {"outcome", "unknown"}});
            return false;
        }
        return false;
    }

    std::optional<Code> CaptureRefusal(const WpdAgentV2StatePayload& state, const CameraHolds& holds, std::uint32_t serial,
        const WpdAgentV3Placement& placement, CaptureKind kind) {
        if (capture_) return Code::CaptureRunning;
        // A remake of the result's composite (#445): no capture begins until it ends. The holds are said first, as for a capture that is not
        // running (the capture's status stays ended meanwhile).
        if (RemakeRunning()) {
            if (!holds.holds_readable) return Code::HoldRecordUnreadable;
            if (!holds.holds.empty()) return Code::CameraHold;
            return Code::CaptureRunning;
        }
        if (SettingsBusy()) return Code::SettingsWriteHold;
        // A session that runs on one camera (#460): the capture of one camera is judged by the cameras that were found, and the capture of
        // the pair, which needs both, is refused after the holds with compositeNotReady (a Live that runs and a composite that cannot be
        // made; CaptureSayOf gives it the sentence of that case). With two cameras `one_camera` is false and LivePresent is Live.
        const bool one_camera = kind == CaptureKind::pair && OneCameraRunning(state);
        const bool live = !capture_close_unconfirmed_ && !PreparationBlocksControls() && LivePresent(state);
        const bool connected = CaptureConnected();
        const bool focus_busy = FocusConnected() && boundaries_.focus_busy(stage2_);
        const bool ready = !one_camera && !focus_busy && CaptureReady(state, placement, live, kind);
        const bool checked_settings = holds.holds_readable && holds.holds.empty() && live && ready;
        const auto refusal = WpdAgentV3CapturePairRefusal({false, !holds.holds_readable, !holds.holds.empty(),
            live, ready, checked_settings && SettingsWriteBlocked(), placement.serial == serial});
        return refusal || connected ? refusal : std::optional{Code::CompositeNotReady};
    }

    // #426: a capture whose worker has ended and that only waits for the close after its loan has nothing left to stop.
    bool CanStopCapture() const {
        return capture_ && !capture_->finished && !capture_->control->stop_requested.load() &&
            capture_->control->stage.load() != WpdAgentV3CaptureStatus::Composing;
    }

    std::optional<Code> PreparationRefusal(const WpdAgentV2StatePayload& state,
        const std::vector<std::string>& aliases, std::string_view digest) {
        if (capture_ || RemakeRunning()) return Code::CaptureRunning;
        // An open calibration refuses the preparation, which holds both cameras (R0 §3.3).
        if (const auto refusal = CalibrationRefusalFor(WpdAgentRecalibrationPressKind::holds_cameras)) return refusal->code;
        // A close that was not confirmed (a capture's, the settings screen's or the stage 1 session's) leaves a camera that is not opened
        // again; the recording destination preparation opens both.
        if (LiveRestartBlocked() || Stage1LiveBlocked() || sends_ended_ || !SessionsClosed(state)) return Code::LiveRunning;
        // A focus operation still owns a camera of the Live view: the preparation waits for it like for the Live view.
        if (FocusConnected() && boundaries_.focus_busy(stage2_)) return Code::LiveRunning;
        if (aliases != std::vector<std::string>{"CAM-A", "CAM-B"} || digest.empty()) return Code::HoldRecordUnreadable;
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (!holds.holds_readable) return Code::HoldRecordUnreadable;
        if (!holds.holds.empty()) return Code::CameraHold;
        if (SettingsWriteBlocked()) return Code::SettingsWriteHold;
        return std::nullopt;
    }

    bool PreparationBlocksControls() const noexcept {
        return preparation_worker_.valid() || preparation_close_unconfirmed_;
    }

    std::string_view PreparationControlReason() const noexcept {
        using Block = capture_stage_text::PreparationBlock;
        return capture_stage_text::DescribePreparationBlock(preparation_close_unconfirmed_ ? Block::CloseUnconfirmed : Block::Running);
    }

    void BeginPreparation(std::string digest) {
        preparation_attempted_ = true;
        preparation_deadline_ = WpdAgentStillClock::now() + std::chrono::seconds{30};
        try {
            preparation_worker_ = std::async(std::launch::async,
                [run = boundaries_.prepare_recording_destination, digest = std::move(digest),
                    token = preparation_stop_.get_token(), deadline = preparation_deadline_] {
                    return run(digest, token, deadline);
                });
        } catch (...) {
            // No worker started. The accepted press still has a final result and cannot run again.
        }
    }

    void AdvancePreparation() {
        if (!preparation_worker_.valid()) return;
        if (preparation_worker_.wait_for(std::chrono::seconds{0}) == std::future_status::ready) {
            FinishPreparation();
            return;
        }
        const auto now = WpdAgentStillClock::now();
        if (now >= preparation_deadline_) preparation_stop_.request_stop();
        if (now >= preparation_deadline_ + kWpdAgentStillCloseBudget) {
            preparation_close_unconfirmed_ = true;
            throw std::runtime_error("recording destination worker exceeded its shutdown budget");
        }
    }

    void FinishPreparation() noexcept {
        const auto unconfirmed = [](const auto& body) {
            return body && body->status == RecordingDestinationPreparationStatus::CloseUnconfirmed;
        };
        try {
            preparation_result_ = preparation_worker_.get();
            preparation_close_unconfirmed_ = preparation_close_unconfirmed_ || unconfirmed(preparation_result_->camera_a) ||
                unconfirmed(preparation_result_->camera_b);
        } catch (...) {
            // A worker that cannot attest to its close leaves the hardware boundary closed to new work.
            preparation_close_unconfirmed_ = true;
        }
    }

    static WpdAgentStillCaptureCompletion StopCompletion(const record_store::RunId& id) {
        WpdAgentStillCaptureCompletion completion;
        completion.result.run_id = id.Str();
        completion.result.choices = {WpdAgentV3Choice::Retake};
        for (auto& row : capture_stage_text::DescribeResult(capture_stage_text::ResultReason::StoppedBeforeCapture))
            completion.result.rows.push_back({std::string(row.kind), std::move(row.text)});
        return completion;
    }

    // `purpose` pair freezes through freeze_capture, a calibration shot through freeze_calibration_capture, a one-camera capture (`one_camera_target`
    // 0 or 1, the word of the screen for that camera) through freeze_one_camera; every other line is the same. The run id is made here for every
    // purpose: no entrance takes a run id from the caller. The callers have asked for the room on the disk (CaptureRoomRefusesPress) right before.
    std::optional<Code> BeginCapture(const std::vector<std::string>& aliases, const std::string& digest, std::uint32_t serial,
        WpdAgentCapturePurpose purpose = WpdAgentCapturePurpose::pair, int one_camera_target = -1, std::string camera_word = {}) {
        const auto id = record_store::RunId::Check(record_store::NewRunId());
        if (!id || digest.empty()) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "transaction_context"}});
            return Code::CompositeNotReady;
        }
        const auto deadline = WpdAgentStillClock::now() + std::chrono::seconds{180};
        const bool one_camera = IsOneCameraCapture(purpose);
        if (one_camera != (one_camera_target == 0 || one_camera_target == 1) || (one_camera && !boundaries_.freeze_one_camera)) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "one_camera_target"}});
            return Code::CompositeNotReady;
        }
        if (IsCalibrationCapture(purpose) && !CalibrationConnected()) return Code::CompositeNotReady;
        auto job = one_camera
            ? boundaries_.freeze_one_camera(stage2_, *id, aliases, digest, deadline, serial, one_camera_target)
            : !IsCalibrationCapture(purpose)
            ? boundaries_.freeze_capture(stage2_, *id, aliases, digest, deadline, serial)
            : boundaries_.freeze_calibration_capture(stage2_, *id, aliases, digest, deadline, serial, purpose);
        if (!job || !job->run || !job->finish) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "freeze_failed"}});
            return Code::CompositeNotReady;
        }
        // The view is frozen from here. Until capture_ holds the job, a throw ends the freeze through the finish of the job as it was frozen
        // (the job is not run: nothing was sent to a camera and Live View was not asked to stop).
        std::function<void(const WpdAgentStillCaptureCompletion&)> release;
        try {
            release = job->finish;
            // A pair capture is given the mark of the calibration of the condition that the live session draws with, at its press, for the
            // composite it makes (R0 §3.4). An Agent without the recalibration leaves the job as it is.
            if (purpose == WpdAgentCapturePurpose::pair && CalibrationConnected())
                job = boundaries_.recalibration.mark_pair_job(std::move(*job), DrawnConditionSha256());
            capture_.emplace(ActiveCapture{*id, deadline, WpdAgentStillClock::now() + kWpdAgentStillCloseBudget, std::move(*job)});
        } catch (...) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "refused"}, {"reason", "begin_failed"}});
            try {
                WpdAgentStillCaptureCompletion stopped;
                try { stopped = StopCompletion(*id); } catch (...) {}
                if (release) release(stopped);
                else if (job && job->finish) job->finish(stopped);
            } catch (...) {}
            capture_.reset();
            return Code::CompositeNotReady;
        }
        // From here capture_ holds the job: a throw ends the capture as a stop request that failed does, below.
        try {
            capture_->purpose = purpose;
            capture_->one_camera_target = one_camera_target;
            capture_->had_absent_camera = one_camera && !AbsentAliases().empty();
            capture_->camera_word = std::move(camera_word);
            if (one_camera) capture_->placement = RigPlacementNow();
            // A new capture has begun: the answer of the last one is gone, whatever this one comes to.
            seam_view_.reset();
            ReplaceResultAdjust(std::nullopt);
            // The start of Live View that was kept for the result before is not kept for this capture (#449).
            DropLiveOwed("capture_started");
            // A capture of any kind takes off the mark of a result that was put away (#453); a pair capture moves the machine's revision too.
            ClearPlacementResultClosed();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "accepted"}});
            // #426: an Agent that borrows the open Live View sessions asks their workers to pause, and nothing is sent that stops Live
            // View. Without it, or when the hold cannot be asked now, the capture stops and closes Live View first, as before.
            if (BeginCaptureHold(*capture_)) return std::nullopt;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_stop"}, {"outcome", "requested"}});
        } catch (...) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "request"}, {"outcome", "failed"}, {"reason", "begin_failed"}});
            FinishCapture(StopCompletion(*id), false);
            return std::nullopt;
        }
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
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_stop"}, {"outcome", "failed"}});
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
                    capture_worker_overdue_ = true;
                    LogWpdCapture(boundaries_.capture_log, {{"stage", "worker"}, {"outcome", "timeout"}});
                    throw std::runtime_error("capture worker exceeded its shutdown budget");
                }
                // #426: a worker that borrowed the Live View sessions gives them back when its camera transaction is over, before it
                // composes: the stop and close of Live View begins then and is polled while the worker goes on.
                if (active.lent) (void)AdvanceLoanClose(active, false);
                return;
            }
            auto completion = StopCompletion(active.id);
            try { completion = active.worker.get(); }
            catch (...) { LogWpdCapture(boundaries_.capture_log, {{"stage", "worker"}, {"outcome", "failed"}}); }
            if (!active.lent) {
                FinishCapture(std::move(completion), true);
                return;
            }
            active.finished = std::move(completion);
            active.finished_ran = true;
        }
        if (active.finished) {
            // The capture lent the sessions and its worker has ended (or was never launched): it ends once the stop and close after the
            // loan is decided. Live View is started again, as after every capture, only when a worker ran and that close was confirmed.
            if (!AdvanceLoanClose(active, true)) return;
            auto completion = std::move(*active.finished);
            active.finished.reset();
            FinishCapture(std::move(completion), active.finished_ran && active.loan_end == ActiveCapture::LoanEnd::Confirmed);
            return;
        }
        // #426: a stop, the ending of the process or the deadline while the answer to the hold is waited for withdraws the hold; the stop
        // and close of before then ends the capture below, with no shutter.
        if (active.holding && CaptureMustNotStart(active)) WithdrawCaptureHold(active);
        auto closed = WpdAgentCaptureCloseProgress::Failed;
        try { closed = CaptureClosed(); } catch (...) {}
        if (closed == WpdAgentCaptureCloseProgress::Waiting && WpdAgentStillClock::now() < active.live_close_deadline) return;
        if (closed == WpdAgentCaptureCloseProgress::Held && active.holding) {
            // The workers are paused with Live View on: the sessions are lent and the worker is launched, with nothing stopped or closed.
            TakeCaptureLoan(active);
            return;
        }
        if (closed == WpdAgentCaptureCloseProgress::LiveEnded && CaptureHoldConnected()) {
            // Live View ended by itself while the capture waited (a failure of a camera, or a stop): the capture closed nothing and sent
            // nothing to a camera. It ends as a capture that was stopped before its shutter, and no close is left unconfirmed by it.
            active.holding = false;
            active.hold_open = false;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_hold"}, {"outcome", "live_ended"}});
            FinishCapture(StopCompletion(active.id), false);
            return;
        }
        if (closed != WpdAgentCaptureCloseProgress::Closed) {
            capture_close_unconfirmed_ = true;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_close"},
                {"outcome", closed == WpdAgentCaptureCloseProgress::Waiting ? "timeout" : "failed"}});
            FinishCapture(StopCompletion(active.id), false);
            return;
        }
        if (active.holding) {
            // #426: the hold ended without a loan inside stage 2 (a worker did not pause in time, or Live View was off on a body), and
            // the stop and close of before was begun in its place: the capture is taken with Live View closed, in the same press.
            active.holding = false;
            active.hold_open = false;
            active.closed_fallback = true;
            const auto hold_ms = HoldMsText(active);
            LogWpdCapture(boundaries_.capture_log,
                {{"stage", "live_loan"}, {"way", "closed_fallback"}, {"reason", "not_held"}, {"hold_ms", hold_ms}});
        }
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_close"}, {"outcome", "confirmed"}});
        if (active.control->stop_requested.load() || active.control->ending.load() || WpdAgentStillClock::now() >= active.deadline) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "worker"}, {"outcome", "skipped"}, {"reason", "stop_or_deadline"}});
            FinishCapture(StopCompletion(active.id), false);
            return;
        }
        if (!StartCaptureWorker(active)) FinishCapture(StopCompletion(active.id), false);
    }

    void FinishCapture(WpdAgentStillCaptureCompletion completion, bool permit_restart) {
        // #426: no hold and no loan of the Live View sessions stays open past the end of a capture (a throw or the ending of the process
        // may come here with one; every other way has ended it before).
        AbortOpenCaptureHold(*capture_);
        const auto id = capture_->id;
        const bool stopped = capture_->control->stop_requested.load() || capture_->control->ending.load();
        capture_close_unconfirmed_ = capture_close_unconfirmed_ || capture_->control->close_unconfirmed.load();
        if (completion.result.run_id != id.Str()) completion = StopCompletion(id);
        // #426: a capture that handed a shutter over with Live View stopped and closed first, in an Agent that borrows the open sessions
        // for a capture, says so (the focus may have moved at the stop). The row never stops the capture, its composite or its output.
        const bool closed_way_warning = capture_->closed_fallback && ShutterHandedOver(completion);
        try { capture_->job.finish(completion); }
        catch (...) { permit_restart = false; }
        // #458: the approval of the settings never stopped this capture. A pair capture whose shutters were sent while the approval record did
        // not match says so in its result; a one-camera capture reads no approval and keeps no settings.
        const bool pair_settings = !IsOneCameraCapture(capture_->purpose);
        if (pair_settings && completion.shot_without_approval) {
            try { wpd_agent_v3_session_detail::AddSettingsUnapprovedRow(completion.result); }
            catch (...) {}
        }
        if (pair_settings && completion.settings) {
            const auto& settings = *completion.settings;
            try {
                ObservePreflightSettings(settings.digest, settings.bodies[0], settings.bodies[1]);
                // The left/right warning goes with every pair whose settings differ and whose shutter was handed over, approved or not.
                if (settings_.pair && completion.result.camera_side != WpdAgentV3CameraSide::NotSent &&
                    completion.result.rows.size() < kWpdAgentV3MaxRows) {
                    if (auto warning = capture_stage_text::DescribeSettingsWarning(*settings_.pair))
                        completion.result.rows.push_back({std::string(warning->kind), std::move(warning->text)});
                }
            }
            catch (...) { settings_ = {}; }
        }
        // The tilt against the mat is measured once for this pair, after the capture is over. A capture that was not complete and published
        // has no sources; nothing here reads the measurement back into the capture.
        if (!completion.mat_tilt_sources.empty() && boundaries_.measure_mat_tilt) {
            try { mat_tilt_.Queue(std::move(completion.mat_tilt_sources)); }
            catch (...) {}
        }
        const auto purpose = capture_->purpose;
        const bool absent_camera = capture_->had_absent_camera;
        if (IsCalibrationCapture(purpose)) {
            // A calibration shot: its end goes to the flow (TakeCalibrationShot), every end gives one, and a capture that ended without
            // saying how is a failed shot. No shot shows a result (R0 decision 3): the pair of a shot is the desk's, and the rows that say
            // why a shot failed go to the calibration's rows. Live is never started here: the flow says when.
            auto shot = std::move(completion.calibration);
            if (!shot || shot->purpose != purpose) {
                shot.emplace();
                shot->purpose = purpose;
                shot->end = WpdAgentCalibrationShotEnd::failed;
            }
            calibration_shot_rows_.clear();
            if (shot->end == WpdAgentCalibrationShotEnd::failed) {
                for (auto& row : completion.result.rows)
                    if (row.kind != "settingsWarning" && row.kind != capture_stage_text::kSettingsUnapprovedRowKind)
                        calibration_shot_rows_.push_back(std::move(row));
            }
            // #426: the warning of a shot taken with Live View stopped first goes to the calibration's rows whatever the end of the shot.
            if (closed_way_warning) {
                try { calibration_shot_rows_.push_back(wpd_agent_v3_session_detail::LiveClosedCaptureRow(purpose)); }
                catch (...) {}
            }
            ClearCaptureResult();
            seam_view_.reset();
            calibration_shot_ = std::move(shot);
            capture_.reset();
            return;
        }
        // A one-camera capture shows its own result: made from how it ended, with no composite, no output and nothing to calibrate.
        if (IsOneCameraCapture(purpose))
            completion.result = OneCameraResultOf(completion, capture_->one_camera_target, capture_->camera_word, capture_->placement);
        if (closed_way_warning) {
            try { wpd_agent_v3_session_detail::AddLiveClosedCaptureRow(completion.result, purpose); }
            catch (...) {}
        }
        // #469: the room that is left now that this capture was saved. The last row that is added to the result, and only while there is a place
        // for it. A calibration shot does not come here: its rows say why it failed and nothing else.
        try { wpd_agent_v3_session_detail::AddCaptureRoomRow(completion.result.rows, CaptureRoomNow(RoomRead::for_press)); }
        catch (...) {}
        capture_result_ = std::move(completion.result);
        seam_view_ = std::move(completion.seam_view);
        result_purpose_ = purpose;
        // The hand adjustment of this result starts from its own root, with nothing entered and version 1 shown (#445): only a pair capture
        // whose composite was saved and verified leaves what its remake needs.
        ReplaceResultAdjust(ShouldComposeAtCapture(purpose) ? ResultAdjustOf(std::move(completion.remake), *capture_result_)
                                                            : std::nullopt);
        capture_.reset();
        LogWpdCapture(boundaries_.capture_log, {{"stage", "finish"},
            {"camera_side", WpdAgentV3CameraSideName(capture_result_->camera_side)},
            {"result", WpdAgentV3ResultKindName(capture_result_->kind)},
            {"close_unconfirmed", capture_close_unconfirmed_ ? "1" : "0"}});
        if (!permit_restart || stopped || capture_close_unconfirmed_ || !completion.may_restart || !boundaries_.before_capture_restart) return;
        // Every condition that lets Live View start after this capture holds. When the result is on the screen and a person can put it away
        // (it offers a retake), the one start is kept for that (#449) instead of sent now.
        if (KeepLiveForResult()) {
            HoldLiveForResult(absent_camera);
            return;
        }
        (void)RestartLiveAfterCapture();
    }

    // ---- #426: the capture that borrows the open Live View sessions (ADR-0044) ----
    // The press asks the Live View workers to pause (BeginCaptureHold). Once they are paused with Live View on, the sessions are lent to
    // the job and its worker is launched (TakeCaptureLoan); the worker gives them back when its camera transaction is over, and Live View
    // is stopped and closed then (AdvanceLoanClose). A capture that cannot borrow is taken the way of before in the same press and says
    // so in its result; it is never refused for that. Nothing here sends to a camera: stage 2 and the job do.

    // Whether this Agent borrows the open Live View sessions for a capture: the four boundaries and the wait are installed.
    bool CaptureHoldConnected() const noexcept {
        return boundaries_.capture_hold_begin && boundaries_.capture_hold_cancel && boundaries_.capture_loan_end &&
            boundaries_.capture_loan_abort && boundaries_.capture_closed;
    }

    // The press of a capture. True: the workers were asked to pause, and nothing was sent that stops Live View. False: the capture goes
    // on by the stop and close of Live View; in an Agent that borrows, that is a capture taken the way of before (closed_fallback), for
    // one of three reasons: an earlier loan of this process ended badly (live_open_fallback_), the job cannot take a loan, or the hold
    // cannot be asked now. An Agent without the boundaries writes nothing here and changes nothing.
    bool BeginCaptureHold(ActiveCapture& active) noexcept {
        if (!CaptureHoldConnected()) return false;
        std::string_view reason = "hold_refused";
        if (live_open_fallback_) {
            reason = "process_fallback";
        } else if (!active.job.take_loan) {
            reason = "no_loan";
        } else {
            bool asked = false;
            try { asked = boundaries_.capture_hold_begin(stage2_); } catch (...) {}
            if (asked) {
                active.holding = true;
                active.hold_open = true;
                active.hold_began = WpdAgentStillClock::now();
                LogWpdCapture(boundaries_.capture_log, {{"stage", "live_hold"}, {"outcome", "requested"}});
                return true;
            }
        }
        active.closed_fallback = true;
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_loan"}, {"way", "closed_fallback"}, {"reason", reason}});
        return false;
    }

    // A capture whose worker must not be launched any more: it was asked to stop, the process ends, or its deadline has passed.
    static bool CaptureMustNotStart(const ActiveCapture& active) noexcept {
        return active.control->stop_requested.load() || active.control->ending.load() || WpdAgentStillClock::now() >= active.deadline;
    }

    // The milliseconds since the hold was asked, as a number of the diagnostics (six digits at most).
    static std::string HoldMsText(const ActiveCapture& active) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(WpdAgentStillClock::now() - active.hold_began).count();
        return std::to_string(std::clamp<long long>(elapsed, 0, 999999));
    }

    // A hold that was asked or answered is ended with no capture, by the stop and close of before; the wait of AdvanceCapture polls it
    // with a close budget of its own.
    void WithdrawCaptureHold(ActiveCapture& active) {
        active.holding = false;
        active.hold_open = false;
        try { boundaries_.capture_hold_cancel(stage2_); } catch (...) {}
        active.live_close_deadline = WpdAgentStillClock::now() + kWpdAgentStillCloseBudget;
        const auto hold_ms = HoldMsText(active);
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_hold"}, {"outcome", "withdrawn"}, {"hold_ms", hold_ms}});
    }

    // The loan is ended by the stop and close of before; capture_closed is polled after it. Never throws.
    void EndCaptureLoan() noexcept {
        try { (void)boundaries_.capture_loan_end(stage2_, false); } catch (...) {}
    }

    // Launches the worker of the capture. False: it was not launched (the log says so) and nothing was sent to a camera.
    bool StartCaptureWorker(ActiveCapture& active) {
        try {
            auto frozen = active.job.run;
            auto control = active.control;
            control->stage.store(WpdAgentV3CaptureStatus::Capturing);
            active.worker = std::async(std::launch::async, [this, frozen=std::move(frozen), control=std::move(control)] {
                return frozen(holds_, *control);
            });
            active.worker_started = true;
            return true;
        } catch (...) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "worker"}, {"outcome", "failed"}, {"reason", "launch"}});
            return false;
        }
    }

    // The workers are paused, and each read its body's Live View as on before it paused (stage 2 answers Held only then, which is the
    // 1 that the log says). A stop, the ending or the deadline that came meanwhile withdraws the hold. Otherwise the sessions are lent to
    // the job and its worker is launched. Sessions that cannot be lent: the hold is ended by the stop and close of before, and the capture
    // is taken with Live View closed in the same press. A worker that cannot be launched after the lend: the sessions go back and the
    // capture ends, as one that was stopped before its shutter, once the stop and close after the loan is decided.
    void TakeCaptureLoan(ActiveCapture& active) {
        active.holding = false;
        const auto hold_ms = HoldMsText(active);
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_hold"}, {"outcome", "held"}, {"hold_ms", hold_ms}});
        if (CaptureMustNotStart(active)) {
            WithdrawCaptureHold(active);
            return;
        }
        bool lent = false;
        try { lent = active.job.take_loan && active.job.take_loan(); } catch (...) {}
        if (!lent) {
            active.closed_fallback = true;
            active.hold_open = false;
            EndCaptureLoan();
            active.live_close_deadline = WpdAgentStillClock::now() + kWpdAgentStillCloseBudget;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_loan"}, {"way", "closed_fallback"}, {"reason", "not_lent"},
                {"hold_ms", hold_ms}, {"d1a2_before", "1"}});
            return;
        }
        active.lent = true;
        LogWpdCapture(boundaries_.capture_log,
            {{"stage", "live_loan"}, {"way", "borrowed"}, {"hold_ms", hold_ms}, {"d1a2_before", "1"}});
        if (StartCaptureWorker(active)) return;
        try { if (active.job.return_loan) active.job.return_loan(); } catch (...) {}
        active.finished = StopCompletion(active.id);
        active.finished_ran = false;
    }

    // The stop and close of Live View after a loan. It begins when the worker says that its camera transaction is over (the sessions are
    // back with their workers) or when the worker has ended, whichever is seen first, and it is polled as the close before a capture is,
    // with a close budget of its own. True once it is decided. A close that is not confirmed sets the latch of every unconfirmed close.
    // A fault on a borrowed session, a close that is not confirmed and a Live View that had ended by itself each make every later
    // capture of this process stop and close Live View first (SetLiveOpenFallback). capture_closed is not asked between the lend and the
    // begin of this close: stage 2 would still answer the hold.
    bool AdvanceLoanClose(ActiveCapture& active, bool worker_ended) noexcept {
        using LoanEnd = typename ActiveCapture::LoanEnd;
        if (active.loan_end == LoanEnd::None) {
            if (!worker_ended && !active.control->transaction_ended.load()) return false;
            active.loan_end = LoanEnd::Closing;
            active.hold_open = false;
            active.loan_close_deadline = WpdAgentStillClock::now() + kWpdAgentStillCloseBudget;
            if (active.control->live_fault[0].load() || active.control->live_fault[1].load()) SetLiveOpenFallback("fault");
            EndCaptureLoan();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_loan"}, {"outcome", "closing"},
                {"reason", worker_ended ? "worker_ended" : "transaction_ended"}});
        }
        if (active.loan_end != LoanEnd::Closing) return true;
        auto closed = WpdAgentCaptureCloseProgress::Failed;
        try { closed = CaptureClosed(); } catch (...) {}
        if (closed == WpdAgentCaptureCloseProgress::Waiting && WpdAgentStillClock::now() < active.loan_close_deadline) return false;
        if (closed == WpdAgentCaptureCloseProgress::Closed) {
            active.loan_end = LoanEnd::Confirmed;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_close_after"}, {"outcome", "confirmed"}});
        } else if (closed == WpdAgentCaptureCloseProgress::LiveEnded) {
            // Live View had ended by itself when the loan was over: nothing is left to close, and nothing is left unconfirmed.
            active.loan_end = LoanEnd::LiveEnded;
            SetLiveOpenFallback("live_ended");
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_close_after"}, {"outcome", "live_ended"}});
        } else {
            active.loan_end = LoanEnd::Unconfirmed;
            capture_close_unconfirmed_ = true;
            SetLiveOpenFallback("close_unconfirmed");
            LogWpdCapture(boundaries_.capture_log, {{"stage", "live_close_after"},
                {"outcome", closed == WpdAgentCaptureCloseProgress::Waiting ? "timeout" : "failed"}});
        }
        return true;
    }

    // The backstop: a hold or a loan that is still open when the capture ends on a way that did not end it (a throw, the ending of the
    // process) is ended by the stop of Live View at once, so that no worker stays paused. Sessions that were lent and never used go back
    // first. Nothing in a capture that asked for no hold, and nothing once the end of its hold or of its loan has begun.
    void AbortOpenCaptureHold(ActiveCapture& active) noexcept {
        if (!active.hold_open) return;
        active.hold_open = false;
        active.holding = false;
        if (active.lent && !active.worker_started) {
            try { if (active.job.return_loan) active.job.return_loan(); } catch (...) {}
        }
        try { if (boundaries_.capture_loan_abort) boundaries_.capture_loan_abort(stage2_); } catch (...) {}
        if (active.lent) SetLiveOpenFallback("aborted");
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_hold"}, {"outcome", "aborted"}});
    }

    // From here every capture of this process stops and closes Live View first, and says so in its result. One way: nothing takes it
    // back while the process lives.
    void SetLiveOpenFallback(std::string_view reason) noexcept {
        if (live_open_fallback_) return;
        live_open_fallback_ = true;
        LogWpdCapture(boundaries_.capture_log, {{"stage", "live_loan"}, {"outcome", "fallback_set"}, {"reason", reason}});
    }

    // Whether the capture that ended this way handed a shutter to a camera, as the end of each purpose tells it.
    static bool ShutterHandedOver(const WpdAgentStillCaptureCompletion& completion) noexcept {
        if (completion.result.camera_side != WpdAgentV3CameraSide::NotSent) return true;
        if (completion.one_camera && completion.one_camera->end != WpdAgentOneCameraEnd::not_captured) return true;
        return completion.calibration && completion.calibration->end != WpdAgentCalibrationShotEnd::failed;
    }

    // The ending of the process: the worker of a capture that borrowed did not end in time, and its camera transaction is over (the
    // sessions are back with their workers), so the cameras are still asked to stop and close before the host is told. Never throws.
    void CloseLiveAfterLoanTimeout() noexcept {
        try { stage2_.StopAndClose(); } catch (...) {}
    }

    // Live View is kept stopped for the result that is shown now: the part is on and the result offers a retake, so that a person can put it
    // away and the start that is kept can be sent (invariant: a result that cannot be left is never left with Live View stopped).
    bool KeepLiveForResult() const {
        if (!SupportsResultDismiss() || !capture_result_) return false;
        return std::ranges::find(capture_result_->choices, WpdAgentV3Choice::Retake) != capture_result_->choices.end();
    }

    // Keeps the one start of Live View for the result that is shown now. Nothing is sent. The run id is held in memory only and is not logged.
    // `one_camera_absent`: the capture was one of a session that ran on one camera (#460). The kept start is then not a start of both
    // cameras, so the calibration is not offered as if Live View ran (RecalibrationFacts). It is set here, with the run, and it falls with it
    // (DropLiveOwed, UseLiveOwed). The log line is the same for both.
    void HoldLiveForResult(bool one_camera_absent = false) {
        live_owed_run_ = capture_result_->run_id;
        live_owed_one_camera_ = one_camera_absent;
        LogWpdCapture(boundaries_.capture_log, {{"live_restart", "held"}});
    }

    // Drops the kept start without sending it (a person started Live View, another capture begins, the result goes, the Agent stops). The
    // reason is a fixed word; no run id, device identifier or path is logged. Nothing is logged when nothing was kept.
    void DropLiveOwed(std::string_view reason) noexcept {
        live_owed_one_camera_ = false;
        if (!live_owed_run_) return;
        live_owed_run_.reset();
        LogWpdCapture(boundaries_.capture_log, {{"live_restart", "dropped"}, {"reason", reason}});
    }

    // Why the kept start cannot be sent now, as a fixed word; null when it can. `from_open`: the calibration is being opened from the result,
    // so a flow that is open is not a reason (the open is what asks for the start).
    const char* LiveOwedBlocker(bool from_open) {
        if (capture_) return "capture_running";
        if (LiveRestartBlocked()) return "close_unconfirmed";
        if (PreparationBlocksControls()) return "preparation";
        if (SettingsBusy()) return "settings_busy";
        if (SettingsPanelOpen()) return "settings_panel";
        if (!from_open && CalibrationRefusalFor(WpdAgentRecalibrationPressKind::holds_cameras)) return "calibration_open";
        return nullptr;
    }

    // The kept start can be sent now (it exists and nothing in LiveOwedBlocker stops it).
    bool OwedLiveUsable(bool from_open) { return live_owed_run_ && LiveOwedBlocker(from_open) == nullptr; }

    // Sends the kept start once. The kept start is erased first, so a start that is refused or fails is never sent again; then it is sent
    // through ResumeLiveOnce, which reads the holds again, tells the host (before_capture_restart) and sends one StartLive. `word` is the
    // fixed word of the log for the way it was used. Never throws.
    void UseLiveOwed(std::string_view word, bool from_open) noexcept {
        if (!live_owed_run_) return;
        live_owed_run_.reset();
        live_owed_one_camera_ = false;
        try {
            if (const char* blocker = LiveOwedBlocker(from_open)) {
                LogWpdCapture(boundaries_.capture_log, {{"live_restart", "dropped"}, {"reason", blocker}});
                return;
            }
            if (ResumeLiveOnce()) {
                LogWpdCapture(boundaries_.capture_log, {{"live_restart", word}});
            } else {
                LogWpdCapture(boundaries_.capture_log, {{"live_restart", "dropped"}, {"reason", "not_started"}});
            }
        } catch (...) {
            LogWpdCapture(boundaries_.capture_log, {{"live_restart", "dropped"}, {"reason", "not_started"}});
        }
    }

    // The result of a one-camera capture, made from `completion.one_camera->end` and never from the pair's rows. `target` is the body the
    // session asked for; a completion that names another body, or none, did not capture the asked one. The result never claims a saved
    // photograph without the original of that camera in its images, so the end is `not_captured` when that image is missing.
    //   - saved: kind originalsOnly with that one original; the sentences of DescribeOneCameraResult (Saved).
    //   - uncertain: kind none and no image; the sentence says it could not be told whether the shot ended.
    //   - not captured: kind none and no image; when a shutter was sent the sentence says no photograph was made, otherwise the rows of the
    //     capture (stopped before capture, settings, saving) are kept as they are, since none of them names a pair.
    //   - a deadline that passed after the shutter was sent adds the sentence of the deadline. Unless the photograph is saved, the result is
    //     then the "could not be confirmed" one with no image, also when the folder holds an original that the end does not count (M3) and
    //     when the shutter outcome was uncertain (M4); the hold notice is kept as it is.
    //   - saved at `placement` (the placement at the press) with the shot body turned and the placement not today's (#304): one row of the
    //     kind "result" says that the original is saved as the body took it (rig_layout_text.hpp kResultOriginalsAsShotDraft, a draft), after
    //     the sentences above. Today's placements, an upright body and an empty `placement` add nothing.
    // The hold notice and the row of the hand presses that were dropped are the capture's and are kept in their order. The choices are the
    // retake alone and there is no warning, as CheckOneCameraResult requires.
    // #466: every row of the result, whichever way it was made (the sentences above, the capture's own rows, a refused check of a body, a
    // mark that was kept, the notice of a hold), names the button of that camera where it says to press ［撮影］: that button cannot be
    // pressed while one camera shows (AdaptRowsToOneCameraShotDraft).
    static WpdAgentV3Result OneCameraResultOf(const WpdAgentStillCaptureCompletion& completion, int target, const std::string& camera_word,
        const std::optional<a0::m2::experimental::RigPlacement>& placement = std::nullopt) {
        namespace stage_text = capture_stage_text;
        WpdAgentV3Result result = completion.result;
        const std::string alias = target == 0 ? "CAM-A" : target == 1 ? "CAM-B" : std::string{};
        const bool named = !alias.empty() && completion.one_camera && completion.one_camera->target == target;
        auto end = named ? completion.one_camera->end : WpdAgentOneCameraEnd::not_captured;
        std::optional<WpdAgentV3Image> original;
        for (const auto& image : completion.result.images) {
            if (image.role == WpdAgentV3ImageRole::Original && image.camera_alias && *image.camera_alias == alias) {
                original = image;
                break;
            }
        }
        if (end == WpdAgentOneCameraEnd::saved && !original) end = WpdAgentOneCameraEnd::not_captured;
        result.images.clear();
        result.kind = WpdAgentV3ResultKind::None;
        if (end == WpdAgentOneCameraEnd::saved) {
            result.images.push_back(*original);
            result.kind = WpdAgentV3ResultKind::OriginalsOnly;
        }
        result.choices = {WpdAgentV3Choice::Retake};
        result.warnings.clear();
        result.seam_column.reset();
        result.record.gate.reset();
        result.record.tolerance.reset();
        result.record.decision = WpdAgentV3RecordDecision::None;
        result.record.photo_correction = WpdAgentV3PhotoCorrection::NotGiven;
        result.record.over_line = false;
        if (!alias.empty()) result.one_camera = alias;

        std::vector<WpdAgentV3Row> kept, own;
        for (const auto& row : completion.result.rows) {
            if (row.kind == "holdNotice" || row.kind == "handNotice") kept.push_back(row);
            else if (row.kind != "settingsWarning" && row.kind != stage_text::kSettingsUnapprovedRowKind) own.push_back(row);
        }
        const bool shutter_sent = completion.result.camera_side != WpdAgentV3CameraSide::NotSent || end != WpdAgentOneCameraEnd::not_captured;
        // Past the deadline with no photograph saved (M3, M4): whether the camera made one cannot be told, and a folder may hold the original
        // that the end does not count, so the result shows no image and says it could not be confirmed.
        const bool unconfirmed = end == WpdAgentOneCameraEnd::uncertain ||
            (result.record.past_deadline && end != WpdAgentOneCameraEnd::saved);
        // #466: a shutter that the capture core knows made no photograph says why and what to do (a draft sentence); every other end that
        // sent a shutter keeps the sentence of an unknown cause.
        const auto no_photograph = named ? completion.one_camera->no_photograph : CaptureNoPhotograph::none;
        const bool repeated_silent = named && completion.one_camera->quiet_hold == QuietHoldKept::repeated_silent_failure;
        // #466: a hold remains, nothing names why and the photograph did not arrive: it says what reached the Agent and the steps of the hold.
        const auto no_original = named ? completion.one_camera->no_original : WpdAgentNoOriginal::none;
        const auto reason = end == WpdAgentOneCameraEnd::saved ? stage_text::OneCameraResult::Saved
            : unconfirmed ? stage_text::OneCameraResult::CaptureUncertain
            : repeated_silent ? stage_text::OneCameraResult::NoPhotographRepeated
            : no_photograph == CaptureNoPhotograph::out_of_focus ? stage_text::OneCameraResult::NoPhotographOutOfFocus
            : no_photograph == CaptureNoPhotograph::no_photograph_notice ? stage_text::OneCameraResult::NoPhotographNoNotice
            : no_original == WpdAgentNoOriginal::focus_answered ? stage_text::OneCameraResult::NoOriginalFocusAnswered
            : no_original == WpdAgentNoOriginal::silent ? stage_text::OneCameraResult::NoOriginalUnexplained
            : stage_text::OneCameraResult::NoPhotograph;
        std::vector<WpdAgentV3Row> rows;
        const auto described = shutter_sent ? stage_text::DescribeOneCameraResult(reason, camera_word) : std::nullopt;
        // #466: the sentences of that reason replace the notice of a hold that speaks of notices that could not be read (they were read to
        // their end). Only when they were made: without them (no word for the camera) the notice stays.
        if (described && (reason == stage_text::OneCameraResult::NoOriginalFocusAnswered ||
                reason == stage_text::OneCameraResult::NoOriginalUnexplained))
            std::erase_if(kept, [](const WpdAgentV3Row& row) { return row.kind == "holdNotice"; });
        if (described) {
            for (const auto& row : *described) rows.push_back({std::string(row.kind), row.text});
            if (result.record.past_deadline) {
                for (auto& row : stage_text::DescribeResult(stage_text::ResultReason::Deadline))
                    rows.push_back({std::string(row.kind), std::move(row.text)});
            }
        } else {
            // No shutter was sent, or the screen has no word for the camera: the capture's own rows say it (none names a pair).
            rows = std::move(own);
        }
        // The capture of one body does not add this row itself (its setup carries no placement), so it is made here, once.
        if (end == WpdAgentOneCameraEnd::saved && placement && (target == 0 || target == 1) &&
            rig_layout_text::OriginalStandsAsShot(*placement, static_cast<std::size_t>(target)) &&
            std::ranges::none_of(rows, [](const WpdAgentV3Row& row) { return row.text == rig_layout_text::kResultOriginalsAsShotDraft; }))
            rows.push_back({"result", std::string(rig_layout_text::kResultOriginalsAsShotDraft)});
        for (auto& row : kept) rows.push_back(std::move(row));
        stage_text::AdaptRowsToOneCameraShotDraft(rows);
        // Six rows at most (two sentences of the end or of the capture's own reason, two of a refused check or the deadline, the row of the
        // original as shot, the notices of the hold and of the hand presses), so this does not happen today. Over the limit, the row that a full
        // list gives up goes first (#304: the newest row that is neither a notice of a hold nor of a kept kind, as AppendHoldNotice chooses it),
        // and the others keep their order.
        while (rows.size() > kWpdAgentV3MaxRows) {
            const auto give_up = wpd_agent_still_capture_detail::RowToGiveUp(rows, true);
            if (!give_up) {
                rows.resize(kWpdAgentV3MaxRows);
                break;
            }
            rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
        }
        result.rows = std::move(rows);
        return result;
    }

    // The one restart of Live after a capture: the holds are read again and must be readable and none, the host is told, one StartLive.
    // False when Live was not started. Never throws.
    bool RestartLiveAfterCapture() {
        try {
            // A close that was not confirmed refuses StartLive for good, and the Agent that said it sends nothing more keeps its word.
            if (LiveRestartBlocked() || Stage1LiveBlocked() || sends_ended_) return false;
            // Stage 2 still ends the session before (#457): its StartLive would be refused, so the host is not told of a restart and nothing is
            // sent. A stage 2 that does not say has no such wait.
            if constexpr (requires(Stage2Session& stage) { stage.LiveStartWaitsForSessionEnd(); }) {
                if (stage2_.LiveStartWaitsForSessionEnd()) return false;
            }
            const auto current = ReadCameraHolds(holds_, holds_location_, RegisteredAliases(), MapDigest());
            if (!current.holds_readable || !current.holds.empty()) return false;
            boundaries_.before_capture_restart();
            WpdAgentV2Request request;
            request.operation = WpdAgentV2Operation::Press;
            request.press = WpdAgentV2Press::StartLive;
            const bool taken = stage2_.Press(request);
            if (taken) NoteLiveStartSent();
            return taken;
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
        // The words of the two summaries are the place each camera stands in now (CAM-A, CAM-B): with today's placement "左" and "右".
        const auto words = ColumnWords(RigPlacementNow());
        const auto described = capture_stage_text::DescribeSettings(
            static_cast<capture_stage_text::SettingsStatus>(settings_.status), settings_.summary, settings_.difference,
            settings_.pair ? &*settings_.pair : nullptr, words[0], words[1]);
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

    // ---- The hand adjustment of the result and its remake from the saved photos (#445) ----
    // The hand amount of the result screen is Δ, entered on top of the root of the shown result's capture (WpdAgentRemakeBasis::root). A step
    // is checked off the host lock as a live hand step is (the same check, a cover gate of its own), a remake composes version n into its own
    // folder from the two saved photos. Neither uses a camera, a hold or the live view; the next capture's result replaces all of it.
    struct ResultAdjustState {
        WpdAgentRemakeBasis basis;                        // of the capture whose result is shown; `basis.root` is set
        std::string run_id;
        a0::m2::experimental::HandCounts delta;           // entered on the result screen since the capture
        a0::m2::experimental::HandCounts delta_shown;     // the Δ of the version shown (0 for version 1)
        a0::m2::experimental::RegisteredMapping solved;   // the position for root + Δ, as the check gave it
        a0::m2::experimental::RegisteredMapping capture_solved;   // the position for root + 0 (the capture's own, for a hand root)
        std::uint32_t next_revision{2};                   // the next number of a version; a number is never used again
        WpdAgentV3ResultAdjustStatus status{WpdAgentV3ResultAdjustStatus::Idle};
        std::optional<result_adjust_text::RemakeFailure> failure;
        std::optional<LiveHandResult> step_refusal;       // the last step that the check refused, until the next press is taken
        std::uint32_t steps_dropped{0};                   // the steps dropped with `step_refusal`: the ones that waited, and the late ones (#446)
        std::uint32_t refused_serial{0};                  // adjustSerial of the answer that first carries `step_refusal` (meaningful only while it is set)
        bool condition_changed{false};                    // the condition in force was found not to be the capture's
        LiveHandChecker checker;                          // made on the first step
        // ---- The keeping of the position as the calibration (#471) ----
        std::optional<a0::m2::experimental::HandCounts> kept_delta;   // the Δ whose position the last keep placed (empty: none was kept)
        std::string kept_revision_sha256;                 // the revision that keep placed: the condition this result goes by from then on
        bool kept_position_only{false};                   // the kept position differs along the seam from the one that was drawn (a slope of the paper)
        std::optional<result_adjust_text::KeepFailure> keep_failure;   // the last keep that placed nothing, until the next press is taken
        // A condition known to be in force although the live session does not draw with it yet: the one the calibration read when it
        // composed this result, or the revision a keep of this result placed. It holds while the live session still says what it said then
        // (`drawn_at_vouch`): a start of Live reads the condition again and is asked from then on.
        std::string vouched_sha256;
        std::string drawn_at_vouch;
    };
    struct ResultKeep {
        std::future<WpdAgentHandKeepOutcome> worker;
        std::string run_id;
        a0::m2::experimental::HandCounts delta;
    };
    struct ResultStepCheck {
        std::future<LiveHandCheck> worker;
        std::string run_id;
        a0::m2::experimental::HandCounts delta, total;
    };
    struct ResultRemake {
        std::future<WpdAgentRemakeOutcome> worker;
        std::string run_id;
        std::uint32_t revision{};
        a0::m2::experimental::HandCounts delta;
        WpdAgentStillClock::time_point started;
    };
    enum class AdjustOffered { no_composite, not_offered, condition_changed, offered };

    bool RemakeRunning() const noexcept { return remake_.has_value(); }
    bool KeepRunning() const noexcept { return keep_.has_value(); }
    // #471: the Agent was given the keeping of a position as the calibration (the calibration's product boundaries make it).
    bool KeepConnected() const noexcept { return static_cast<bool>(boundaries_.recalibration.keep_hand); }

    // The condition that the hand adjustment of the result goes by: the revision that a keep of this result placed last, else the condition
    // the composite was made with. A remake still composes with the composite's own condition (the basis holds it); the revision that was
    // kept is that condition with the kept position as its base pose.
    static const std::string& ResultConditionOf(const ResultAdjustState& adjust) noexcept {
        return adjust.kept_revision_sha256.empty() ? adjust.basis.condition_sha256 : adjust.kept_revision_sha256;
    }
    void VouchResultCondition(ResultAdjustState& adjust, std::string sha256) {
        adjust.vouched_sha256 = std::move(sha256);
        adjust.drawn_at_vouch = DrawnConditionSha256();
    }
    // Whether the condition in force is the one the result goes by. in_force: the live session draws with it, or it was vouched for and the
    // live session has not read a condition since. unknown: the live session has read no condition v3 (nothing is refused for good).
    enum class ResultConditionNow { in_force, changed, unknown };
    ResultConditionNow ResultConditionState(const ResultAdjustState& adjust) {
        const auto& expected = ResultConditionOf(adjust);
        const auto drawn = DrawnConditionSha256();
        if (!drawn.empty() && drawn == expected) return ResultConditionNow::in_force;
        if (!expected.empty() && adjust.vouched_sha256 == expected && drawn == adjust.drawn_at_vouch) return ResultConditionNow::in_force;
        return drawn.empty() ? ResultConditionNow::unknown : ResultConditionNow::changed;
    }

    // Bumps adjustSerial (Δ, the version, the status, whether it is offered, or the result changed; a check ended; a step waits). It stays at
    // the largest value the pipe carries once there, as the placement serial does.
    void BumpAdjustSerial() noexcept {
        if (adjust_serial_ < kWpdAgentV3MaxCounter) ++adjust_serial_;
    }

    // Bumps adjustSerial and makes it the basis (design 4.3 of #446): a step or a reset made on an answer older than the basis is refused
    // with seenSerialChanged. Moved when the result changes (ReplaceResultAdjust), when the version changes (a remake that was saved), when
    // the offer changes (the condition changed, in BeginRemake and before a preview), on a reset, and when a remake starts and ends.
    void MoveAdjustBasis() noexcept {
        BumpAdjustSerial();
        adjust_basis_serial_ = adjust_serial_;
    }

    void ReplaceResultAdjust(std::optional<ResultAdjustState> next) {
        result_adjust_ = std::move(next);
        pending_steps_.clear();
        ReleaseResultPreview();
        MoveAdjustBasis();
    }

    // A check of a step runs or steps wait for it (#446).
    bool ResultStepChecking() const noexcept { return adjust_check_.has_value() || !pending_steps_.empty(); }

    // The steps that wait behind a step that was refused are not entered (they were pressed on the amount that was refused): dropped, and
    // counted for the sentence of the refusal. A step is never moved to the end of the range instead.
    void DropPendingSteps(ResultAdjustState& adjust) noexcept {
        adjust.steps_dropped = static_cast<std::uint32_t>(pending_steps_.size());
        pending_steps_.clear();
    }

    // After a check ended: the steps that wait start in their order, each on the amount entered so far, until one is being checked or none
    // waits. A step that is taken without a check (a total of 0) or refused before one is done here too.
    void RunPendingSteps() {
        while (!adjust_check_ && !pending_steps_.empty()) {
            if (!result_adjust_ || AdjustOffer() != AdjustOffered::offered || remake_) {
                pending_steps_.clear();
                return;
            }
            const auto press = std::move(pending_steps_.front());
            pending_steps_.pop_front();
            (void)BeginResultStep(press);
        }
    }

    // What the session keeps of a pair capture's result for its hand adjustment: empty when the capture left no remake basis for this result
    // or its root (the hand adjustment is then not offered).
    static std::optional<ResultAdjustState> ResultAdjustOf(std::optional<WpdAgentRemakeBasis> basis, const WpdAgentV3Result& result) {
        if (!basis || basis->run_id != result.run_id || result.kind != WpdAgentV3ResultKind::Composite) return std::nullopt;
        ResultAdjustState state;
        state.run_id = result.run_id;
        if (basis->root) {
            const auto& root = *basis->root;
            state.capture_solved = root.base;
            if (root.kind == WpdAgentResultRootKind::hand && basis->given)
                state.capture_solved = a0::m2::experimental::RegisteredMapping{basis->given->mapping.pose, basis->given->mapping.surface, std::nullopt};
            state.solved = state.capture_solved;
        }
        state.basis = std::move(*basis);
        return state;
    }

    // Whether the shown result's composite is offered for the hand adjustment.
    AdjustOffered AdjustOffer() const {
        // A pair capture's composite, and the composite of a decided calibration that came with its basis (#471). A one-camera capture's
        // result and every other result of a calibration are never offered, and say nothing about it.
        const auto purpose = result_purpose_.value_or(WpdAgentCapturePurpose::pair);
        if (!capture_result_ || capture_result_->kind != WpdAgentV3ResultKind::Composite || IsOneCameraCapture(purpose))
            return AdjustOffered::no_composite;
        if (IsCalibrationCapture(purpose) && (purpose != WpdAgentCapturePurpose::calibration_decided || !result_adjust_ ||
            result_adjust_->run_id != capture_result_->run_id || !result_adjust_->basis.root))
            return AdjustOffered::no_composite;
        if (!result_adjust_ || result_adjust_->run_id != capture_result_->run_id || !result_adjust_->basis.root)
            return AdjustOffered::not_offered;
        if (result_adjust_->condition_changed) return AdjustOffered::condition_changed;
        return AdjustOffered::offered;
    }

    // Why an AdjustResult press cannot be taken now whatever it asks (seams 5.1 rows 1 and 2): the cameras are held by something else, or a
    // remake runs. Every one of them is captureRunning, the one code of the press for it. A check of a step that runs does not refuse a step
    // (it waits, #446); it refuses a reset and a remake (PressAdjustResult).
    std::optional<Code> AdjustBlocked() {
        // sends_ended_: the Agent has said that it sends nothing more to a camera (readSendsEnded), so no remake begins from here.
        if (sends_ended_ || PreparationBlocksControls() || capture_ || CalibrationRefusalFor(WpdAgentRecalibrationPressKind::other) ||
            SettingsBusy())
            return Code::CaptureRunning;
        if (remake_ || keep_) return Code::CaptureRunning;
        return std::nullopt;
    }

    // Whether the position on the screen can be kept as the calibration (#471), apart from what runs: the Agent has the keep, the result's
    // condition has a revision of its own, and the amount entered is not the one already kept (before a keep: not zero, since the position
    // of no hand amount is the one the calibration gave).
    bool KeepOffered(const ResultAdjustState& adjust) const noexcept {
        if (!KeepConnected() || adjust.basis.provisional) return false;
        return adjust.kept_delta ? adjust.delta != *adjust.kept_delta : !adjust.delta.IsZero();
    }

    // The buttons of the result screen, by the rules of the press (one function for the answer and the press). A step can be pressed while
    // fewer than kResultStepQueueMax steps wait, also while one is checked; reset and remake only when no check runs and no step waits.
    WpdAgentV3ResultAdjustAllowed AdjustAllowed() {
        WpdAgentV3ResultAdjustAllowed allowed;
        if (AdjustOffer() != AdjustOffered::offered || AdjustBlocked()) return allowed;
        const auto& adjust = *result_adjust_;
        const bool checking = ResultStepChecking();
        allowed.step = pending_steps_.size() < kResultStepQueueMax;
        allowed.reset = !checking && !adjust.delta.IsZero();
        allowed.remake = !checking && adjust.delta != adjust.delta_shown && adjust.next_revision <= kWpdAgentV3MaxResultRevision;
        allowed.keep = !checking && KeepOffered(adjust);
        return allowed;
    }

    // Whether the screen's answer is new enough for the press (#446): a step and a reset take any answer from the basis on (the screen
    // presses on before it has read the answer of its last press), a remake and a keep only the newest answer (they take the Δ the screen
    // showed).
    bool SeenAdjustSerialTaken(const WpdAgentV3AdjustResultPress& press) const noexcept {
        if (press.action == WpdAgentV3ResultAdjustAction::Remake || press.action == WpdAgentV3ResultAdjustAction::Keep)
            return press.seen_adjust_serial == adjust_serial_;
        return press.seen_adjust_serial >= adjust_basis_serial_ && press.seen_adjust_serial <= adjust_serial_;
    }

    // An AdjustResult press (seams 5.1), judged in this order: the cameras are held or something of the result screen runs, the result is not
    // the one on the screen or is not offered, the screen's answer is old; then the action.
    std::optional<Code> PressAdjustResult(const WpdAgentV3Request& request) {
        if (!SupportsResultAdjust()) throw std::runtime_error("the hand adjustment of the result is unavailable");
        const auto press = WpdAgentV3AdjustResultPressOf(request);
        if (const auto blocked = AdjustBlocked()) return blocked;
        // A step waits behind a check up to the length of the queue; a reset and a remake wait for no check.
        if (press.action == WpdAgentV3ResultAdjustAction::Step ? pending_steps_.size() >= kResultStepQueueMax : ResultStepChecking())
            return Code::CaptureRunning;
        if (!capture_result_ || press.run_id != capture_result_->run_id || AdjustOffer() != AdjustOffered::offered)
            return Code::CompositeNotReady;
        if (!SeenAdjustSerialTaken(press)) return Code::SeenSerialChanged;
        switch (press.action) {
        case WpdAgentV3ResultAdjustAction::Step:
            // A step pressed on an answer older than the one that carries the refusal was pressed before the person could see it: it is
            // not entered, and the Agent counts it with the steps that waited, so that the sentence of the refusal says how many presses
            // were not entered. It is taken (not refused), is not checked and moves nothing; a press on the answer of the refusal or a
            // later one is a new press and is handled below.
            if (auto& adjust = *result_adjust_; adjust.step_refusal && press.seen_adjust_serial < adjust.refused_serial) {
                if (adjust.steps_dropped < kWpdAgentV3MaxCounter) ++adjust.steps_dropped;
                BumpAdjustSerial();
                return std::nullopt;
            }
            if (ResultStepChecking()) {
                pending_steps_.push_back(press);
                BumpAdjustSerial();
                return std::nullopt;
            }
            return BeginResultStep(press);
        case WpdAgentV3ResultAdjustAction::Reset: {
            auto& adjust = *result_adjust_;
            if (adjust.delta.IsZero()) return std::nullopt;
            adjust.delta = {};
            adjust.solved = adjust.capture_solved;
            adjust.step_refusal.reset();
            adjust.steps_dropped = 0;
            adjust.status = WpdAgentV3ResultAdjustStatus::Idle;
            adjust.failure.reset();
            adjust.keep_failure.reset();
            preview_wanted_ = true;
            MoveAdjustBasis();
            return std::nullopt;
        }
        case WpdAgentV3ResultAdjustAction::Remake: return BeginRemake();
        case WpdAgentV3ResultAdjustAction::Keep: return BeginKeep();
        }
        throw std::logic_error("unknown action of an AdjustResult press");
    }

    // One hand step on the result screen: Δ + the step, on the root's base. A total of 0, and the capture's own Δ of 0, are not checked; any
    // other total is checked by a worker off the host lock, and Tick takes its answer. A sum out of the range of the counts is refused and Δ stays.
    std::optional<Code> BeginResultStep(const WpdAgentV3AdjustResultPress& press) {
        namespace m2 = a0::m2::experimental;
        auto& adjust = *result_adjust_;
        const auto& root = *adjust.basis.root;
        adjust.status = WpdAgentV3ResultAdjustStatus::Idle;
        adjust.failure.reset();
        adjust.keep_failure.reset();
        adjust.step_refusal.reset();
        adjust.steps_dropped = 0;
        const auto step = LiveHandCountsOf(wpd_agent_v3_session_detail::ResultHandButtonOf(press.direction),
            wpd_agent_v3_session_detail::ResultHandStepSizeOf(press.size));
        m2::HandCounts delta, total;
        try {
            delta = m2::AddHandCounts(adjust.delta, step);
            total = m2::AddHandCounts(root.counts, delta);
        } catch (const std::out_of_range&) {
            LiveHandResult refused;
            refused.outcome = LiveHandOutcome::refused_range;
            refused.total = adjust.delta;
            adjust.step_refusal = std::move(refused);
            DropPendingSteps(adjust);
            BumpAdjustSerial();
            adjust.refused_serial = adjust_serial_;
            return std::nullopt;
        }
        if (delta.IsZero() || total.IsZero()) {
            adjust.delta = delta;
            adjust.solved = delta.IsZero() ? adjust.capture_solved : root.base;
            preview_wanted_ = true;
            BumpAdjustSerial();
            return std::nullopt;
        }
        try {
            if (!adjust.checker) {
                if (!adjust.basis.condition) throw std::runtime_error("the capture's condition is not kept");
                adjust.checker = boundaries_.result_hand_checker(*adjust.basis.condition);
            }
            LiveHandProposal proposal;
            proposal.base = root.base;
            proposal.total = total;
            adjust_check_ = ResultStepCheck{std::async(std::launch::async, [checker = adjust.checker, proposal] {
                return EvaluateLiveHandCheck(checker, proposal);
            }), adjust.run_id, delta, total};
        } catch (...) {
            adjust_check_.reset();
            LiveHandCheck failed;
            failed.detail = "the check of the step could not start";
            adjust.step_refusal = wpd_agent_v3_session_detail::ResultHandRefusalOf(failed, total);
            DropPendingSteps(adjust);
        }
        BumpAdjustSerial();
        if (adjust.step_refusal) adjust.refused_serial = adjust_serial_;
        return std::nullopt;
    }

    // The remake of version n (seams 5.1 row 7): nothing to do when Δ is the shown version's; refused when the numbers are used up, when the
    // condition in force is not the capture's (the folder is not made) and when the version's folder is there already (its number is used).
    // Otherwise the folder and the intent record are made and a worker composes, by the press time and 180 s.
    std::optional<Code> BeginRemake() {
        auto& adjust = *result_adjust_;
        if (adjust.delta == adjust.delta_shown) return std::nullopt;
        const auto revision = record_store::ReviewRevisionNumber::Check(adjust.next_revision);
        if (!revision) return Code::CompositeNotReady;
        if (const auto now = ResultConditionState(adjust); now != ResultConditionNow::in_force) {
            if (now == ResultConditionNow::changed) NoteResultConditionChanged();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "revision"}, {"outcome", "refused"}, {"reason", "condition_changed"}});
            return Code::CompositeNotReady;
        }
        adjust.keep_failure.reset();
        const auto& root = *adjust.basis.root;
        a0::m2::experimental::ConfirmedPosition position;
        std::vector<unsigned char> intent;
        try {
            position = WpdAgentRemakePositionOf(adjust.basis, root, adjust.delta, adjust.solved);
            const auto shown = capture_result_->revision.value_or(1U);
            const auto text = WpdAgentRevisionIntentText(adjust.basis, root, revision->Value(), shown, adjust.delta);
            intent.assign(text.begin(), text.end());
        } catch (...) {
            return Code::CompositeNotReady;
        }
        auto prepared = WpdAgentRemakePrepared::failed;
        try { if (adjust.basis.prepare) prepared = adjust.basis.prepare(*revision, intent); } catch (...) {}
        ++adjust.next_revision;
        adjust.step_refusal.reset();
        switch (prepared) {
        case WpdAgentRemakePrepared::exists:
            LogWpdCapture(boundaries_.capture_log, {{"stage", "revision"}, {"outcome", "refused"}, {"reason", "folder_exists"}});
            BumpAdjustSerial();
            return Code::CompositeNotReady;
        case WpdAgentRemakePrepared::failed:
            LogWpdCapture(boundaries_.capture_log, {{"stage", "revision"}, {"outcome", "failed"}, {"reason", "write_failed"}});
            adjust.status = WpdAgentV3ResultAdjustStatus::Failed;
            adjust.failure = result_adjust_text::RemakeFailure::write_failed;
            MoveAdjustBasis();
            return std::nullopt;
        case WpdAgentRemakePrepared::created: break;
        }
        const auto started = WpdAgentStillClock::now();
        try {
            remake_ = ResultRemake{std::async(std::launch::async, [compose = adjust.basis.compose, revision = *revision, position,
                deadline = started + std::chrono::seconds{180}] { return compose(revision, position, deadline); }),
                adjust.run_id, revision->Value(), adjust.delta, started};
            adjust.status = WpdAgentV3ResultAdjustStatus::Remaking;
            adjust.failure.reset();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "revision"}, {"outcome", "started"}});
            // The remake reads the photos itself: the preview's decoded originals are let go so that the two are not held at once (#446).
            ReleaseResultPreview();
        } catch (...) {
            remake_.reset();
            adjust.status = WpdAgentV3ResultAdjustStatus::Failed;
            adjust.failure = result_adjust_text::RemakeFailure::internal;
        }
        MoveAdjustBasis();
        return std::nullopt;
    }

    // The keep of the position on the screen as the calibration (#471): the position that the check of the last step gave (the one the
    // preview draws and a remake composes with: a pose and, when the capture's position had one, a paper surface) becomes the base pose of
    // the next revision of the result's condition. The host turns a position with a surface into the pose that draws the same at the seam's
    // middle (a record has no surface) and says how far the kept position is from the drawn one along the seam. A worker asks the host for
    // it (the read of the revision in force and of its profile, the cover check at the pose, the write through the calibration's entrance,
    // which asks again whether the parent is still in force); Tick takes its answer. Nothing of a camera is touched, and the result, its
    // versions and the amount entered stay as they are.
    std::optional<Code> BeginKeep() {
        auto& adjust = *result_adjust_;
        if (!KeepOffered(adjust)) return Code::CompositeNotReady;
        // A condition that is known to have changed is not written on. One that the live session has not read yet is left to the host,
        // which reads the revision in force itself and refuses when it is not the result's.
        if (ResultConditionState(adjust) == ResultConditionNow::changed) {
            NoteResultConditionChanged();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "keep"}, {"outcome", "refused"}, {"reason", "condition_changed"}});
            return Code::CompositeNotReady;
        }
        WpdAgentHandKeepRequest request;
        request.condition_sha256 = ResultConditionOf(adjust);
        request.pose = adjust.solved.pose;
        request.surface = adjust.solved.surface;
        request.threads = ResultPreviewThreads();
        adjust.keep_failure.reset();
        adjust.step_refusal.reset();
        adjust.steps_dropped = 0;
        try {
            keep_ = ResultKeep{std::async(std::launch::async, [keep = boundaries_.recalibration.keep_hand, request] {
                try { return keep(request); }
                catch (...) { return WpdAgentHandKeepOutcome{}; }
            }), adjust.run_id, adjust.delta};
            LogWpdCapture(boundaries_.capture_log, {{"stage", "keep"}, {"outcome", "started"}});
        } catch (...) {
            keep_.reset();
            adjust.keep_failure = result_adjust_text::KeepFailure::write_failed;
            LogWpdCapture(boundaries_.capture_log, {{"stage", "keep"}, {"outcome", "failed"}, {"reason", "not_started"}});
        }
        MoveAdjustBasis();
        return std::nullopt;
    }

    // The words of a keep that placed no revision. A revision that may stand all the same is said as such.
    static std::optional<result_adjust_text::KeepFailure> KeepFailureOf(const WpdAgentHandKeepOutcome& outcome) noexcept {
        using F = result_adjust_text::KeepFailure;
        switch (outcome.end) {
        case WpdAgentHandKeepEnd::kept:
        case WpdAgentHandKeepEnd::condition_changed: return std::nullopt;
        case WpdAgentHandKeepEnd::no_revision:
        case WpdAgentHandKeepEnd::profile_unreadable: return F::unreadable;
        case WpdAgentHandKeepEnd::nothing_to_keep: return F::same_position;
        case WpdAgentHandKeepEnd::outside_range: return F::outside_range;
        case WpdAgentHandKeepEnd::not_covered: return F::not_covered;
        case WpdAgentHandKeepEnd::record_refused:
        case WpdAgentHandKeepEnd::write_failed: return outcome.may_be_written ? F::may_be_written : F::write_failed;
        }
        return F::write_failed;
    }
    static constexpr std::string_view KeepEndCode(WpdAgentHandKeepEnd end) noexcept {
        switch (end) {
        case WpdAgentHandKeepEnd::kept: return "kept";
        case WpdAgentHandKeepEnd::no_revision: return "no_revision";
        case WpdAgentHandKeepEnd::condition_changed: return "condition_changed";
        case WpdAgentHandKeepEnd::profile_unreadable: return "profile_unreadable";
        case WpdAgentHandKeepEnd::nothing_to_keep: return "nothing_to_keep";
        case WpdAgentHandKeepEnd::outside_range: return "outside_range";
        case WpdAgentHandKeepEnd::not_covered: return "not_covered";
        case WpdAgentHandKeepEnd::record_refused: return "record_refused";
        case WpdAgentHandKeepEnd::write_failed: return "write_failed";
        }
        return "unknown";
    }

    // The condition in force is not the capture's (found by a remake or before a preview): the hand adjustment of this result is no longer
    // offered, the steps that wait are dropped and the preview lets the saved photos go.
    void NoteResultConditionChanged() {
        if (!result_adjust_) return;
        result_adjust_->condition_changed = true;
        pending_steps_.clear();
        ReleaseResultPreview();
        MoveAdjustBasis();
    }

    // From Tick: the answer of a step's check and the end of a remake. An answer for a result that is no longer shown is dropped. A version
    // that was saved replaces the result and its seamView answer; one that failed leaves the shown version, its folder and its record as they are.
    void AdvanceResultAdjust() {
        const auto ready = [](const auto& future) {
            return future.valid() && future.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
        };
        if (adjust_check_ && ready(adjust_check_->worker)) {
            auto ended = std::move(*adjust_check_);
            adjust_check_.reset();
            LiveHandCheck check;
            try { check = ended.worker.get(); }
            catch (...) { check.status = LiveHandCheck::Status::error; check.detail = "the check of the step failed"; }
            ResultAdjustState* refused_now = nullptr;
            if (result_adjust_ && result_adjust_->run_id == ended.run_id) {
                auto& adjust = *result_adjust_;
                if (check.status == LiveHandCheck::Status::accepted) {
                    adjust.delta = ended.delta;
                    adjust.solved = a0::m2::experimental::RegisteredMapping{check.mapping.pose, check.mapping.surface, std::nullopt};
                    adjust.step_refusal.reset();
                    adjust.steps_dropped = 0;
                    preview_wanted_ = true;
                } else {
                    adjust.step_refusal = wpd_agent_v3_session_detail::ResultHandRefusalOf(check, ended.total);
                    DropPendingSteps(adjust);
                    refused_now = &adjust;
                    LogWpdCapture(boundaries_.capture_log, {{"stage", "result_step"}, {"outcome", "refused"},
                        {"reason", LiveHandOutcomeCode(adjust.step_refusal->outcome)}});
                }
            }
            BumpAdjustSerial();
            if (refused_now) refused_now->refused_serial = adjust_serial_;
            // The steps pressed meanwhile start now, one after the other (#446).
            RunPendingSteps();
        }
        if (remake_ && ready(remake_->worker)) {
            auto ended = std::move(*remake_);
            remake_.reset();
            WpdAgentRemakeOutcome outcome;
            try { outcome = ended.worker.get(); }
            catch (...) { outcome = {}; }
            if (result_adjust_ && result_adjust_->run_id == ended.run_id && capture_result_ && capture_result_->run_id == ended.run_id) {
                auto& adjust = *result_adjust_;
                if (outcome.end == WpdAgentRemakeEnd::saved && outcome.result && outcome.result->run_id == ended.run_id) {
                    // The rows that the capture added after its composite (the remade result is made without them) go with the version.
                    auto remade = std::move(*outcome.result);
                    try { wpd_agent_v3_session_detail::CarryCaptureRows(*capture_result_, remade); } catch (...) {}
                    capture_result_ = std::move(remade);
                    seam_view_ = std::move(outcome.seam_view);
                    adjust.delta_shown = ended.delta;
                    adjust.status = WpdAgentV3ResultAdjustStatus::Idle;
                    adjust.failure.reset();
                } else {
                    adjust.status = WpdAgentV3ResultAdjustStatus::Failed;
                    adjust.failure = wpd_agent_v3_session_detail::RemakeFailureOf(outcome.end);
                    // The remake let the saved photos go when it began. When the amounts entered differ from the shown version's, the preview
                    // of those amounts is asked for again without waiting for a press: it reads the photos again and draws, and sends nothing
                    // to a camera and writes nothing.
                    if (adjust.delta != adjust.delta_shown) preview_wanted_ = true;
                }
            }
            MoveAdjustBasis();
        }
        // The end of a keep (#471). A revision that was placed, or that may have been, is read again (ReloadRigCondition): a Live View that
        // runs draws with it at once, one that is stopped from its next start, and so does the next capture.
        if (keep_ && ready(keep_->worker)) {
            auto ended = std::move(*keep_);
            keep_.reset();
            WpdAgentHandKeepOutcome outcome;
            try { outcome = ended.worker.get(); }
            catch (...) { outcome = {}; }
            const bool kept = outcome.end == WpdAgentHandKeepEnd::kept && !outcome.revision_sha256.empty();
            if (kept || outcome.may_be_written) ReloadRigCondition();
            LogWpdCapture(boundaries_.capture_log, {{"stage", "keep"}, {"outcome", kept ? "kept" : "failed"},
                {"reason", KeepEndCode(outcome.end)}});
            if (result_adjust_ && result_adjust_->run_id == ended.run_id) {
                auto& adjust = *result_adjust_;
                if (kept) {
                    adjust.kept_delta = ended.delta;
                    adjust.kept_revision_sha256 = outcome.revision_sha256;
                    adjust.kept_position_only = outcome.seen_difference_px > result_adjust_text::kKeptDifferenceSaidPx;
                    adjust.keep_failure.reset();
                    VouchResultCondition(adjust, outcome.revision_sha256);
                } else if (outcome.end == WpdAgentHandKeepEnd::condition_changed) {
                    NoteResultConditionChanged();
                } else {
                    adjust.keep_failure = KeepFailureOf(outcome).value_or(result_adjust_text::KeepFailure::write_failed);
                }
            }
            MoveAdjustBasis();
        }
    }

    // ---- The preview of a remake (#446) ----
    // The three crops of the seam of the shown version's seam view, drawn again from the two saved photos for the Δ entered, before the remake
    // is pressed. Display only: nothing is written (no record, no output, no report, no setting) and nothing is sent to a camera. The photos are
    // read once, after the first press that wants a preview (never by reading state, resultAdjust or resultPreview), and let go when a capture
    // starts, the result or its version changes, a remake starts, the condition changes, the session stops, and five minutes after their last
    // use. One job runs at a time; the newest Δ wins: a job that ends for an older Δ is dropped and the newest is drawn once more.
    struct ResultPreviewState {
        std::uint32_t serial{0};                          // previewSerial: one more for each Δ a preview is asked for
        WpdAgentV3ResultPreviewStatus status{WpdAgentV3ResultPreviewStatus::None};
        std::optional<a0::m2::experimental::HandCounts> target;       // the Δ of `serial` (empty: no preview is asked for)
        std::optional<a0::m2::experimental::HandCounts> shown_delta;  // the Δ whose crops are held below (empty: none)
        std::array<std::string, 3> jpeg;                  // the crops, in the order of `places`
        std::array<WpdAgentV3SeamViewCrop, 3> places;     // where they are in the shown version's picture
        std::optional<result_preview_text::Failure> failure;
        bool photo_correction_may_differ{false};
    };
    // What a job of the preview ended with: the photos read (a load) or the three crops (a drawing), or why it failed.
    struct ResultPreviewEnd {
        std::optional<result_preview_text::Failure> failure;
        WpdAgentPreviewSource source;
        std::array<std::string, 3> jpeg;
        bool photo_correction_may_differ{false};
        a0::m2::experimental::RemakePreviewTimes times;
        std::uint32_t encode_ms{0};
        std::uint64_t held_bytes{0};
    };
    struct ResultPreviewJob {
        std::future<ResultPreviewEnd> worker;
        bool load{false};
        std::uint64_t generation{0};                      // preview_generation_ when it started: a job of photos let go is dropped
        std::uint32_t serial{0};
        a0::m2::experimental::HandCounts delta;
        std::array<WpdAgentV3SeamViewCrop, 3> places;
        unsigned threads{1};
    };
    static constexpr std::size_t kResultStepQueueMax = 10;
    static constexpr std::chrono::minutes kResultPreviewIdleRelease{5};

    // The Δ a preview is wanted for now: the hand adjustment is offered, no remake runs, a press asked for a preview since the photos were
    // last let go, and Δ is not the shown version's.
    std::optional<a0::m2::experimental::HandCounts> PreviewTarget() const {
        if (!preview_wanted_ || preview_stopping_ || remake_ || AdjustOffer() != AdjustOffered::offered) return std::nullopt;
        const auto& adjust = *result_adjust_;
        if (adjust.delta == adjust.delta_shown) return std::nullopt;
        return adjust.delta;
    }

    // Lets the decoded photos go and forgets the preview (its number stays, so that an old number never names a new picture). A job that
    // runs is not waited for: it ends on its own, is dropped, and its reference to the photos goes with it.
    void ReleaseResultPreview() noexcept {
        preview_source_.reset();
        preview_wanted_ = false;
        ++preview_generation_;
        const auto serial = preview_.serial;
        preview_ = ResultPreviewState{};
        preview_.serial = serial;
    }

    // The threads of a drawing: all logical processors but two (the live view keeps its own), at least one. The pixels do not depend on it.
    static unsigned ResultPreviewThreads() noexcept {
        const unsigned logical = std::thread::hardware_concurrency();
        return std::clamp(logical > 2U ? logical - 2U : 1U, 1U, 256U);
    }

    // Why a job of the preview failed, in the three reasons of the screen; never the exception's own words.
    static result_preview_text::Failure ResultPreviewFailureOf(const std::exception_ptr& error) noexcept {
        using Failure = result_preview_text::Failure;
        using Unavailable = a0::m2::experimental::RemakePreviewFailure;
        auto failure = Failure::internal;
        try {
            std::rethrow_exception(error);
        } catch (const a0::m2::experimental::RemakePreviewUnavailable& unavailable) {
            if (unavailable.Failure() == Unavailable::photos_changed) failure = Failure::photos_changed;
            else if (unavailable.Failure() == Unavailable::memory) failure = Failure::memory;
        } catch (const std::bad_alloc&) {
            failure = Failure::memory;
        } catch (...) {
        }
        return failure;
    }

    static std::string_view ResultPreviewFailureCode(result_preview_text::Failure failure) noexcept {
        switch (failure) {
        case result_preview_text::Failure::photos_changed: return "photos_changed";
        case result_preview_text::Failure::memory: return "memory";
        case result_preview_text::Failure::internal: return "internal";
        }
        return "internal";
    }

    // One crop of a drawing as the JPEG the pipe carries: BGR to BGRA, the encoder of the live composite picture, and the checks of the
    // answer (the size of the place, SOI and EOI, at most kWpdAgentMaxFrameBytes). Throws when the crop cannot be carried.
    static std::string ResultPreviewCropJpeg(const std::function<std::vector<std::uint8_t>(const WpdAgentPreviewCropPixels&)>& encode,
        const a0::m2::render::BgrImage& region, const WpdAgentV3SeamViewCrop& place) {
        if (region.width != place.width || region.height != place.height ||
            region.bgr.size() != static_cast<std::size_t>(region.width) * region.height * 3U)
            throw std::runtime_error("a crop of the preview is not the size of its place");
        WpdAgentPreviewCropPixels pixels;
        pixels.width = region.width;
        pixels.height = region.height;
        pixels.bytes.resize(static_cast<std::size_t>(region.width) * region.height * 4U);
        for (std::size_t pixel = 0, count = static_cast<std::size_t>(region.width) * region.height; pixel < count; ++pixel) {
            pixels.bytes[pixel * 4U] = region.bgr[pixel * 3U];
            pixels.bytes[pixel * 4U + 1U] = region.bgr[pixel * 3U + 1U];
            pixels.bytes[pixel * 4U + 2U] = region.bgr[pixel * 3U + 2U];
            pixels.bytes[pixel * 4U + 3U] = 255U;
        }
        const auto bytes = encode(pixels);
        WpdAgentV3ResultPreviewCrop crop{place, std::string(bytes.begin(), bytes.end())};
        if (wpd_agent_v3_detail::CheckResultPreviewCrop(crop) != nullptr) throw std::runtime_error("a crop of the preview cannot be carried");
        return std::move(crop.jpeg);
    }

    // The places of the three crops of the shown version's seam view, top, middle and bottom. Empty when the seam view has none for this run.
    std::optional<std::array<WpdAgentV3SeamViewCrop, 3>> ResultPreviewPlaces(const std::string& run_id) const {
        if (!seam_view_ || !seam_view_->present || seam_view_->run_id != run_id || !seam_view_->seam.available) return std::nullopt;
        std::array<WpdAgentV3SeamViewCrop, 3> places;
        constexpr std::array slots{WpdAgentV3SeamCropSlot::Top, WpdAgentV3SeamCropSlot::Middle, WpdAgentV3SeamCropSlot::Bottom};
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const auto found = std::ranges::find(seam_view_->seam.crops, slots[i], &WpdAgentV3SeamViewCrop::slot);
            if (found == seam_view_->seam.crops.end()) return std::nullopt;
            places[i] = *found;
        }
        return places;
    }

    // A job of the preview does not start while the cameras are held by something else (the preparation, a capture, a calibration, the
    // settings screen), while a remake runs, or while the session stops. Capture never waits for a job that runs.
    bool ResultPreviewHeldBack() {
        return PreparationBlocksControls() || capture_ || CalibrationRefusalFor(WpdAgentRecalibrationPressKind::other) || SettingsBusy() ||
            remake_ || preview_stopping_;
    }

    void FailResultPreview(result_preview_text::Failure failure) {
        preview_.status = WpdAgentV3ResultPreviewStatus::Failed;
        preview_.failure = failure;
        // The screen drops the crops it holds on a failed answer, so the held Δ goes with them.
        preview_.shown_delta.reset();
        preview_.jpeg = std::array<std::string, 3>{};
        LogWpdCapture(boundaries_.capture_log, {{"stage", "result_preview"}, {"outcome", "failed"}, {"reason", ResultPreviewFailureCode(failure)}});
    }

    // From Tick, after AdvanceResultAdjust: takes the end of a job, follows Δ, starts a load or a drawing, and lets the photos go when unused.
    void AdvanceResultPreview() {
        FinishResultPreviewJob();
        const auto target = PreviewTarget();
        if (target != preview_.target) {
            preview_.target = target;
            preview_.failure.reset();
            preview_.photo_correction_may_differ = false;
            if (target) {
                if (preview_.serial < kWpdAgentV3MaxCounter) ++preview_.serial;
                preview_.status = preview_source_ ? WpdAgentV3ResultPreviewStatus::Drawing : WpdAgentV3ResultPreviewStatus::Loading;
            } else {
                // No preview is asked for: the screen drops the three crops it holds, so the held Δ goes with them (the next sentence
                // must not say that a previous preview is on the screen).
                preview_.status = WpdAgentV3ResultPreviewStatus::None;
                preview_.shown_delta.reset();
                preview_.jpeg = std::array<std::string, 3>{};
            }
        }
        const bool waiting = preview_.status == WpdAgentV3ResultPreviewStatus::Loading ||
            preview_.status == WpdAgentV3ResultPreviewStatus::Drawing;
        if (target && waiting && !preview_job_ && !ResultPreviewHeldBack()) StartResultPreviewJob(*target);
        if (preview_source_ && !preview_job_ && std::chrono::steady_clock::now() - preview_last_used_ >= kResultPreviewIdleRelease)
            preview_source_.reset();
    }

    // Starts the load of the photos (none held) or the drawing of `delta`, after the check that the condition in force is the capture's.
    void StartResultPreviewJob(const a0::m2::experimental::HandCounts& delta) {
        auto& adjust = *result_adjust_;
        const auto condition_now = ResultConditionState(adjust);
        if (condition_now == ResultConditionNow::changed) {
            LogWpdCapture(boundaries_.capture_log, {{"stage", "result_preview"}, {"outcome", "refused"}, {"reason", "condition_changed"}});
            NoteResultConditionChanged();
            return;
        }
        if (condition_now != ResultConditionNow::in_force || !adjust.basis.load_preview || !adjust.basis.draw_preview ||
            !boundaries_.result_preview_encoder) {
            FailResultPreview(result_preview_text::Failure::internal);
            return;
        }
        ResultPreviewJob job;
        job.generation = preview_generation_;
        job.serial = preview_.serial;
        job.delta = delta;
        job.threads = ResultPreviewThreads();
        a0::m2::experimental::ConfirmedPosition position;
        try {
            position = WpdAgentRemakePositionOf(adjust.basis, *adjust.basis.root, delta, adjust.solved);
            if (!preview_source_) {
                job.load = true;
                job.worker = std::async(std::launch::async, [load = adjust.basis.load_preview, position] {
                    ResultPreviewEnd end;
                    try {
                        end.source = load(position);
                        if (!end.source) end.failure = result_preview_text::Failure::internal;
                    } catch (...) {
                        end.failure = ResultPreviewFailureOf(std::current_exception());
                    }
                    return end;
                });
            } else {
                const auto places = ResultPreviewPlaces(adjust.run_id);
                if (!places) {
                    FailResultPreview(result_preview_text::Failure::internal);
                    return;
                }
                job.places = *places;
                std::array<a0::m2::experimental::RasterRect, 3> rects{};
                for (std::size_t i = 0; i < rects.size(); ++i)
                    rects[i] = a0::m2::experimental::RasterRect{job.places[i].left, job.places[i].top, job.places[i].width, job.places[i].height};
                job.worker = std::async(std::launch::async, [draw = adjust.basis.draw_preview, encode = boundaries_.result_preview_encoder,
                    source = preview_source_, position, rects, places = job.places, threads = job.threads] {
                    ResultPreviewEnd end;
                    try {
                        auto drawing = draw(source, position, std::span<const a0::m2::experimental::RasterRect>(rects), threads);
                        if (drawing.regions.size() != places.size()) throw std::runtime_error("the preview drew another number of crops");
                        end.times = drawing.times;
                        end.held_bytes = drawing.held_bytes;
                        end.photo_correction_may_differ = drawing.photo_correction_may_differ;
                        const auto encode_started = std::chrono::steady_clock::now();
                        for (std::size_t i = 0; i < places.size(); ++i) end.jpeg[i] = ResultPreviewCropJpeg(encode, drawing.regions[i], places[i]);
                        const auto encode_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - encode_started).count();
                        end.encode_ms = static_cast<std::uint32_t>(std::clamp<long long>(encode_ms, 0, 999999));
                    } catch (...) {
                        end = ResultPreviewEnd{};
                        end.failure = ResultPreviewFailureOf(std::current_exception());
                    }
                    return end;
                });
            }
        } catch (...) {
            // The position cannot be made or the worker cannot start (no thread, no memory): the preview says so, and the Agent goes on.
            FailResultPreview(ResultPreviewFailureOf(std::current_exception()));
            return;
        }
        preview_last_used_ = std::chrono::steady_clock::now();
        preview_job_ = std::move(job);
    }

    // The end of a job: one for photos that were let go is dropped; a load keeps the photos for the drawings that follow; a drawing for
    // another number than the newest is dropped (the newest is drawn next), one for the newest is shown, with the log line of its times.
    void FinishResultPreviewJob() {
        if (!preview_job_ || !preview_job_->worker.valid() ||
            preview_job_->worker.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
            return;
        auto ended = std::move(*preview_job_);
        preview_job_.reset();
        ResultPreviewEnd end;
        try {
            end = ended.worker.get();
        } catch (...) {
            end = ResultPreviewEnd{};
            end.failure = ResultPreviewFailureOf(std::current_exception());
        }
        preview_last_used_ = std::chrono::steady_clock::now();
        if (ended.generation != preview_generation_) return;
        const bool newest = ended.serial == preview_.serial && preview_.target == ended.delta;
        if (end.failure) {
            if (newest) FailResultPreview(*end.failure);
            return;
        }
        if (ended.load) {
            preview_source_ = std::move(end.source);
            // The photos of this result were read once: a later read of them says so (the run id is held in memory only).
            if (capture_result_) preview_loaded_run_ = capture_result_->run_id;
            if (preview_.status == WpdAgentV3ResultPreviewStatus::Loading) preview_.status = WpdAgentV3ResultPreviewStatus::Drawing;
            return;
        }
        LogResultPreviewTimes(end, ended.threads);
        if (!newest) return;
        preview_.jpeg = std::move(end.jpeg);
        preview_.places = ended.places;
        preview_.shown_delta = ended.delta;
        preview_.photo_correction_may_differ = end.photo_correction_may_differ;
        preview_.failure.reset();
        preview_.status = WpdAgentV3ResultPreviewStatus::Shown;
    }

    // The one log line of a drawing: numbers only (no run, no path, no hash, no position).
    void LogResultPreviewTimes(const ResultPreviewEnd& end, unsigned threads) {
        if (!boundaries_.capture_log) return;
        try {
            const auto held_mb = end.held_bytes / (1024U * 1024U);
            boundaries_.capture_log("result_preview_ms load_ms=" + std::to_string(end.times.load_ms) + " level_ms=" +
                std::to_string(end.times.level_ms) + " plan_ms=" + std::to_string(end.times.plan_ms) + " region_ms=" +
                std::to_string(end.times.region_ms) + " encode_ms=" + std::to_string(end.encode_ms) + " threads=" + std::to_string(threads) +
                " held_mb=" + std::to_string(held_mb));
        } catch (...) {}
    }

    // The tilt against the mat of a camera, for its level row. Display only. The direction is the one seen on the camera's picture as the
    // placement now turns it; the value is the one measured, and a turn does not mark it old (#342 marks a value old only by the body's level).
    WpdAgentV3PhotoTilt PhotoTiltFor(const std::string& alias) {
        namespace m2 = a0::m2::experimental;
        m2::QuarterTurns turns{};
        if (const auto body = m2::RigBodyOfAlias(alias)) turns = m2::TurnsOf(RigPlacementNow(), *body);
        return wpd_agent_v3_session_detail::PhotoTiltOf(mat_tilt_.Snapshot(alias), MatTiltBoard::Clock::now(), turns);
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
        if (capture_ || capture_close_unconfirmed_ || PreparationBlocksControls()) return false;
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
    // The run of the result for which the one start of Live View is kept (#449; hold_live_for_result). Memory only, never logged and never
    // on the pipe. It is made when a capture whose result is shown, or a recalibration composite shown as a result, ends; it is used
    // only by a DismissResult press for the same run or by the opening of the calibration (UseLiveOwed), erased first; and it is dropped
    // when a person starts Live View, a capture begins, the result goes or is replaced, or the Agent stops (DropLiveOwed).
    std::optional<std::string> live_owed_run_;
    // The start kept in live_owed_run_ is the one of a capture of a session that ran on one camera (#460). Set with live_owed_run_ by
    // HoldLiveForResult, which always writes it, and dropped whenever live_owed_run_ is (DropLiveOwed, UseLiveOwed, the refused calibration
    // shot of BeginCalibrationCapture puts it back with the run). Read only together with live_owed_run_.
    bool live_owed_one_camera_{false};
    // The run of the result that a person put away with DismissResult (#453). Read only for the liveIdle row.
    std::optional<std::string> result_put_away_run_;
    // The moment the Agent sent the start of Live View that a camera is starting from, and whether a state has shown a camera starting since
    // (#453): the seconds of the row "liveStarting" are counted from it, with the clock of the Agent.
    std::optional<WpdAgentStillClock::time_point> live_start_sent_at_;
    bool live_start_seen_{false};
    // The answer to seamView for the composite of capture_result_ (the last capture's), made by the capture; empty for any other result.
    std::optional<WpdAgentV3SeamView> seam_view_;
    bool capture_close_unconfirmed_{false};
    // The capture worker did not end within its shutdown budget: the stop of the session does not wait for it a second time.
    bool capture_worker_overdue_{false};
    // #426: a loan of the Live View sessions ended with a fault, with a close that was not confirmed, with Live View ended by itself, or by
    // the backstop: every later capture of this process stops and closes Live View first (SetLiveOpenFallback). Memory only.
    bool live_open_fallback_{false};
    bool preparation_attempted_{};
    // The note under the placement when the last change could not be kept (a draft sentence); empty otherwise.
    std::string rig_record_note_;
    // The decision of the last fresh read of the record of an earlier write and when it was read (SettingsRecordBlocks). Only the answer to
    // rigLayout uses it (SettingsWriteBlockedForView); every reader is on the host lock's thread.
    struct SettingsRecordSeen {
        bool blocks{false};
        WpdAgentStillClock::time_point at{};
    };
    mutable std::optional<SettingsRecordSeen> settings_record_seen_;
    // What the room on the disk was when it was read last (CaptureRoomNow, #469). Every reader is on the host lock's thread.
    struct CaptureRoomRead {
        CaptureRoomSeen seen;
        WpdAgentStillClock::time_point at{};
    };
    std::optional<CaptureRoomRead> capture_room_seen_;
    bool preparation_close_unconfirmed_{};
    // The session is stopping (set by RequestStop); the settings screen stops its worker and offers nothing.
    bool settings_stopping_{};
    bool settings_close_unconfirmed_{};
    // CameraSendsEnded was true once (#451). Kept, so that the answer never turns back to false, and read by the paths that could begin
    // work that sends to a camera or writes (a calibration, a remake, the settings screen, the recording destination preparation and the
    // restart of Live), which refuse from then on.
    bool sends_ended_{};
    // The longest write (120 s), the watchdog's limit (12 s) and the close budget.
    static constexpr std::chrono::milliseconds kSettingsWriteCloseWait{std::chrono::seconds{120} + std::chrono::seconds{12} + kWpdAgentStillCloseBudget};
    WpdAgentStillClock::time_point preparation_deadline_;
    std::stop_source preparation_stop_;
    std::optional<RecordingDestinationPreparationPairResult> preparation_result_;
    std::future<RecordingDestinationPreparationPairResult> preparation_worker_;
    std::vector<CameraHold> visible_holds_;
    SettingsRead settings_;
    std::random_device random_;
    std::unordered_set<std::uint32_t> settings_serials_;
    MatTiltBoard mat_tilt_;
    std::optional<WpdAgentCalibrationShot> calibration_shot_;
    // The rows that say why the last calibration shot failed (empty for a shot that did not fail), given to the calibration with the shot.
    std::vector<WpdAgentV3Row> calibration_shot_rows_;
    std::optional<WpdAgentCapturePurpose> result_purpose_;
    // The hand adjustment of the shown result (#445): its state, the check of a step and the remake that run, and the serial of its answer.
    std::optional<ResultAdjustState> result_adjust_;
    std::optional<ResultStepCheck> adjust_check_;
    std::optional<ResultRemake> remake_;
    std::optional<ResultKeep> keep_;                      // #471: the keep of the position as the calibration that runs
    std::uint32_t adjust_serial_{0};
    // The steps pressed while a check runs, in their order (#446), and the oldest adjustSerial that a step or a reset may be pressed on.
    std::deque<WpdAgentV3AdjustResultPress> pending_steps_;
    std::uint32_t adjust_basis_serial_{0};
    // The preview of a remake (#446): its state, the decoded photos, the one job that runs, when the photos were last used, whether a press
    // asked for a preview since they were last let go, the count of the times they were let go, and whether the session stops.
    ResultPreviewState preview_;
    WpdAgentPreviewSource preview_source_;
    std::optional<ResultPreviewJob> preview_job_;
    std::chrono::steady_clock::time_point preview_last_used_{};
    bool preview_wanted_{false};
    // The run whose two saved photos were read once (kept across the release of the photos; another run does not match it). Memory only.
    std::string preview_loaded_run_;
    std::uint64_t preview_generation_{0};
    bool preview_stopping_{false};
};

} // namespace a0::phase0::experimental
