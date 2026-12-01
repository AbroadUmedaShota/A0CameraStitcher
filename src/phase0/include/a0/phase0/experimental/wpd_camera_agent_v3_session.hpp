#pragma once

// The dormant stage 3 session. The existing stage 2 session still owns Live View, its workers, and the drawing lanes.
#include "a0/phase0/experimental/camera_hold.hpp"
#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/d810_capture_block_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <numeric>
#include <random>
#include <ranges>
#include <unordered_set>
#include <variant>

namespace a0::phase0::experimental {

using WpdAgentCaptureSettingsValues =
    std::array<std::vector<unsigned char>, kProductCaptureProperties.size()>;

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

inline std::string ApproveRecord(std::string_view digest, const WpdAgentCaptureSettingsValues& values) {
    std::string record = "{\"schemaVersion\":\"a0.camera-agent.wpd-capture-approved-settings.v1\",\"mapSha256\":\"";
    record += digest;
    record += "\",\"values\":[";
    constexpr auto hex = "0123456789abcdef";
    // The v1 schema uses the fixed capture-property order. Exact bytes include each field's length.
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) record += ',';
        record += '"';
        for (const unsigned char byte : values[i]) {
            record += hex[byte >> 4];
            record += hex[byte & 0xfU];
        }
        record += '"';
    }
    return record + "]}";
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
} // namespace wpd_agent_v3_session_detail

template<class Stage2Session>
struct WpdAgentStage3Boundaries {
    record_store::TrustedRecordRoot root;
    // The digest of the current registered identity map, from the trusted registration reader.
    std::function<std::string()> registration_map_digest;
    std::function<D810CaptureHoldDecision()> settings_write_hold{wpd_agent_v3_session_detail::ReadKnownSettingsWriteHold};
    // Future wiring calls the locked position runtime and gives stale presses the same hand notice as Stage 2.
    std::function<bool(Stage2Session&, std::uint32_t)> return_to_automatic;
};

template<class Stage2Session>
class WpdCameraAgentV3Session final {
public:
    template<class... Stage2Args>
    explicit WpdCameraAgentV3Session(WpdAgentStage3Boundaries<Stage2Session> boundaries, Stage2Args&&... stage2_args)
        : boundaries_(std::move(boundaries)), holds_location_(record_store::HoldsLocation::From(boundaries_.root)),
          stage2_(std::forward<Stage2Args>(stage2_args)...) {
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
    void Tick() { stage2_.Tick(); }
    void RequestStop() { stage2_.RequestStop(); }
    void StopAndClose() { stage2_.StopAndClose(); }

    std::variant<WpdAgentV3StatePayload, WpdAgentV3Rejection> State() {
        using namespace wpd_agent_v3_session_detail;
        auto base = stage2_.State();
        const auto* live = std::get_if<WpdAgentV2StatePayload>(&base);
        if (!live) return WpdAgentV3Rejection::AgentFailure;
        const auto aliases = RegisteredAliases();
        const auto digest = MapDigest();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        WpdAgentV3StatePayload state;
        state.cameras = live->cameras;
        state.composite = live->composite;
        state.placement = {static_cast<WpdAgentV3PlacementSource>(live->placement.source), live->placement.serial};
        state.step_cameras = live->step_cameras;
        for (const auto& level : live->level)
            state.level.push_back({level.alias, level.position, level.mark, level.text, {}});
        state.holds_readable = holds.holds_readable;
        for (const auto& hold : holds.holds) state.holds.push_back(DescribeHold(hold));
        state.settings = Settings(digest);
        const auto capture = CaptureRefusal(*live, holds, live->placement.serial);
        const auto capture_reason = capture == WpdAgentV3PressCode::LiveNotRunning
            ? StateReason(text::StateReason::LiveRequiredForCapture) : RefusalText(capture);
        state.capture.allowed = {false, capture, std::string(capture_reason)};
        const auto add = [&](WpdAgentV3Press press, std::optional<WpdAgentV3PressCode> code) {
            state.presses.push_back({press, !code, code ? std::string(RefusalText(*code)) : std::string{}});
        };
        for (const auto& press : live->presses)
            state.presses.push_back({static_cast<WpdAgentV3Press>(press.press), press.allowed, press.reason});
        state.presses.push_back({WpdAgentV3Press::CapturePair, false, std::string(capture_reason)});
        add(WpdAgentV3Press::ReturnToAutomatic, ReturnRefusal(*live));
        add(WpdAgentV3Press::ReleaseCameraHold, ReleaseAvailability(*live, holds));
        add(WpdAgentV3Press::ApproveCaptureSettings, ApprovalAvailability(state.settings.status));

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
        const auto record = ApproveRecord(digest, first);
        settings_.record.assign(record.begin(), record.end());
        settings_.status = MatchesApprovedRecord() ? WpdAgentV3SettingsStatus::Approved : WpdAgentV3SettingsStatus::NotApproved;
    }

    std::optional<WpdAgentV3PressCode> Press(const WpdAgentV3Request& request) {
        using Press = WpdAgentV3Press;
        using Code = WpdAgentV3PressCode;
        if (request.press == Press::StartLive || request.press == Press::StopLive || request.press == Press::StepPosition) {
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
        if (request.press == Press::ReturnToAutomatic) {
            if (const auto refusal = ReturnRefusal(*live)) return refusal;
            if (boundaries_.return_to_automatic(stage2_, request.seen_serial)) return std::nullopt;
            return Code::NoManualPosition;
        }
        const auto digest = MapDigest();
        if (request.press == Press::ApproveCaptureSettings) return Approve(request.seen_settings_serial, digest);
        const auto aliases = RegisteredAliases();
        const auto holds = ReadCameraHolds(holds_, holds_location_, aliases, digest);
        if (request.press == Press::CapturePair) return CaptureRefusal(*live, holds, request.seen_serial);
        if (request.press == Press::ReleaseCameraHold) {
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

private:
    using Code = WpdAgentV3PressCode;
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

    std::optional<Code> ReturnRefusal(const WpdAgentV2StatePayload& state) const {
        if (!Live(state)) return Code::LiveNotRunning;
        if (state.placement.source != WpdAgentV2PlacementSource::Manual || !boundaries_.return_to_automatic)
            return Code::NoManualPosition;
        return std::nullopt;
    }

    bool SettingsWriteBlocked() const {
        try {
            return boundaries_.settings_write_hold().BlocksCapture();
        } catch (...) {
            return true;
        }
    }

    Code CaptureRefusal(const WpdAgentV2StatePayload& state, const CameraHolds& holds, std::uint32_t serial) const {
        const bool composite_ready = state.placement.source == WpdAgentV2PlacementSource::None ||
            state.composite.status != WpdAgentV2CompositeStatus::Unavailable;
        const bool live = Live(state);
        const bool checked_settings = holds.holds_readable && holds.holds.empty() && live && composite_ready;
        const auto refusal = WpdAgentV3CapturePairRefusal({false, !holds.holds_readable, !holds.holds.empty(),
            live, composite_ready, checked_settings && SettingsWriteBlocked(), state.placement.serial == serial});
        // Even if all current evidence is favorable, there is no capture coordinator in this stage.
        return refusal.value_or(Code::CompositeNotReady);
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

    WpdAgentStage3Boundaries<Stage2Session> boundaries_;
    record_store::HoldsLocation holds_location_;
    Stage2Session stage2_;
    CameraHoldSession holds_;
    std::vector<CameraHold> visible_holds_;
    SettingsRead settings_;
    std::random_device random_;
    std::unordered_set<std::uint32_t> settings_serials_;
};

} // namespace a0::phase0::experimental
