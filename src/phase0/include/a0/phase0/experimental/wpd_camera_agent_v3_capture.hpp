#pragma once

#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/rig_layout_text.hpp"
#include "a0/phase0/experimental/seam_view.hpp"
#include "a0/phase0/experimental/still_preflight_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_capture_job.hpp"
#include "a0/phase0/experimental/wpd_product_capture_gate.hpp"
#include "a0/phase0/experimental/wpd_still_persist.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// The values of a capture are read in the order of the capture gate's table (wpd_camera_agent_v3_capture_job.hpp keeps the count without
// reading the gate).
static_assert(kWpdAgentCaptureSettingsCount == kProductCaptureProperties.size(),
    "the capture settings of a body have one entry for each row of the capture gate's table");

[[nodiscard]] inline bool WpdAgentCaptureSettingsPairAllowed(
    const WpdAgentCaptureSettingsValues& left, const WpdAgentCaptureSettingsValues& right) {
    for (std::size_t i = 0; i < kProductCaptureProperties.size(); ++i) {
        const auto code = kProductCaptureProperties[i].code;
        if (!ProductCapturePropertyDataAllowed(code, left[i]) || !ProductCapturePropertyDataAllowed(code, right[i])) return false;
        if (left[i] == right[i]) continue;
        switch (code) {
        case 0x500fu: // ISO
        case 0x500du: // Shutter speed
        case 0x5007u: // Aperture
        case 0x5005u: // White balance
        case 0x500bu: // Metering
            break;
        default:
            return false;
        }
    }
    return true;
}

struct WpdAgentStillPort {
    WpdProductStillChannel::Send exchange;
    std::function<bool()> owns_session;
    std::function<bool()> close;
    std::function<bool()> may_continue;
    // #426 (ADR-0044): the port sends through a Live View session that stays open and was lent to this capture, so the body's Live
    // View is on for the whole capture. The channels of such a port expect it on. False is the port of before: a session that the
    // capture opened for itself, with Live View off.
    bool borrowed{};
};

// WpdAgentStillCaptureSetup is in wpd_camera_agent_v3_capture_job.hpp (a calibration shot keeps it).
struct WpdAgentStillCaptureRequest {
    record_store::RunId id;
    std::array<std::string, 2> aliases;
    std::string registration_digest;
    WpdAgentStillClock::time_point deadline;
    WpdAgentStillCaptureSetup setup;
    WpdAgentCapturePurpose purpose{WpdAgentCapturePurpose::pair};
    // The one body that a one-camera capture shoots with: 0 is CAM-A and 1 is CAM-B (the order of `aliases`). -1 for every other purpose.
    int one_camera_target{-1};
    // Which registered bodies the Live View session found when it started (#460), in the order of `aliases`. It comes only from the frozen
    // view of the session (FreezeProductCaptureWith copies it from the view) and is read only by a one-camera capture: a body that is not
    // present is not opened, gets no hold mark and is sent nothing. The default says both are present; a pair capture and a calibration shot
    // never carry a body that is not.
    std::array<bool, 2> present{true, true};
    // The placement of the two bodies that the frozen view was drawn with (#304, #466). Set for a one-camera capture only, whose setup is
    // empty and so carries none: the words of its rows ("left camera", "right camera") follow the side where each body sits now. Empty: the
    // words of today's placement (CAM-A on the left). Nothing that decides reads it.
    std::optional<a0::m2::experimental::RigPlacement> rig_placement;
};

struct WpdAgentStillCaptureBoundaries {
    // The host retains the lease and opens one registered body at a time for
    // preflight, then both for capture. Every opening rechecks the identity.
    std::function<WpdAgentStillPort(std::string_view, ProductCaptureSession)> open;
    std::function<std::string()> current_registration_digest;
    std::function<bool()> settings_write_hold;
    std::function<void(const a0::m2::experimental::SavedFixedCompositeRegistration&)> verified_review;
    std::function<void(std::string_view)> log;
    // #426 (ADR-0044): called once by the capture when its camera transaction is over (after the hold marks were settled, before
    // anything is composed), and at the latest when the capture is left. The host gives back the sessions the capture borrowed. May
    // be empty; a failure of it changes nothing of the capture.
    std::function<void()> transaction_ended;
};

// #437: the operator app's pair capture declares that its live view takes a position corrected from the photos. A constant of the code.
inline constexpr bool agent_live_takes_photo_correction = true;

namespace wpd_agent_still_capture_detail {

namespace m2 = a0::m2::experimental;
namespace text = capture_stage_text;
namespace records = record_store;
using ResultReason = text::ResultReason;
using CameraSide = WpdAgentV3CameraSide;

inline std::string_view CaptureFailureCode(ResultReason reason) noexcept {
    switch (reason) {
    case ResultReason::NoPhotograph: return "no_photograph";
    case ResultReason::SaveUnavailable: return "save_unavailable";
    case ResultReason::SettingsMismatch: return "settings_mismatch";
    case ResultReason::RegistrationOrWriteHold: return "registration_or_settings_hold";
    case ResultReason::RecordingDestination: return "recording_media";
    case ResultReason::CaptureUncertain: return "capture_uncertain";
    case ResultReason::Deadline: return "deadline";
    case ResultReason::StoppedBeforeCapture: return "stopped_or_preflight_failed";
    default: return "unclassified";
    }
}

inline std::string_view CaptureCameraAlias(int lane) noexcept {
    return lane == 0 ? "CAM-A" : "CAM-B";
}

inline void AppendRows(WpdAgentV3Result& result, ResultReason reason) {
    for (auto& row : text::DescribeResult(reason)) result.rows.push_back({std::string(row.kind), std::move(row.text)});
}

// The rows that the limit of the rows never drops (the same kinds as ResultRowRank of wpd_agent_recalibration_desk.hpp keeps, with the row of
// the version, the warning of a capture whose settings were not approved (#458) and the warning of a capture that was taken with Live View
// stopped first (#426)).
[[nodiscard]] inline bool IsKeptResultRowKind(std::string_view kind) noexcept {
    return kind == "result" || kind == "unconfirmed" || kind == "revision" || kind == "calibrationMark" || kind == "calibration" ||
        kind == "calibrationRevision" || kind == capture_stage_text::kSettingsUnapprovedRowKind ||
        kind == capture_stage_text::kLiveClosedCaptureRowKind;
}

// The row that a full list of rows gives up to make room (#304): the newest row that is neither a notice of a hold nor of a kept kind
// (IsKeptResultRowKind). With `may_take_kept`, when every such row is of a kept kind, the newest row that is not a notice of a hold; the
// caller that must not leave its row out (the notice of a hold) says so. Nothing when there is no such row. This is the one place that says
// which row gives way: AppendHoldNotice, the result of a one-camera capture and the session's own rows (AddSettingsUnapprovedRow,
// CarryCaptureRows) all ask it.
[[nodiscard]] inline std::optional<std::size_t> RowToGiveUp(const std::vector<WpdAgentV3Row>& rows, bool may_take_kept) noexcept {
    for (std::size_t index = rows.size(); index-- > 0;)
        if (rows[index].kind != "holdNotice" && !IsKeptResultRowKind(rows[index].kind)) return index;
    if (may_take_kept) {
        for (std::size_t index = rows.size(); index-- > 0;)
            if (rows[index].kind != "holdNotice") return index;
    }
    return std::nullopt;
}

// The notice of a hold (ResultReason::HoldNotice), the last rows of a capture's result. It is never left out and never makes the list longer
// than the limit: when the list is full, the newest row that is not a notice of a hold and not of a kept kind is dropped first (RowToGiveUp;
// the newest row that is not a notice when every row is of a kept kind), and the other rows keep their order.
//
// The count (#304), the most rows a result of the capture holds before the notice (each a fixed count of AddRow or AppendRows):
//   - a composite (AddComposite): the result 1, unconfirmed 1, the registration lines 7 at most (level, position, photo correction, pose
//     and surface, gate, assessment, time budget), tolerance 1, the notes 3 at most (one per code that the warnings cannot take:
//     SeamDisplacement, SeamUnmeasurable, GateNotRun), uncalibratedLayout 1, remakeRefused 1: 15;
//   - no composite: the reason 2, the rows of a refused check 2 (one per body), the row of the originals as shot 1; or the placement that no
//     condition covers 2, the condition that could not be read 2, a coverage that is short 2, a save that failed 1: 5 at most.
// With the notice (1 row) that is 16 at most, the limit kWpdAgentV3MaxRows itself, so the drop below does not happen today; it keeps the
// notice when a row is added later. The rows that the session adds afterwards (settingsUnapproved, liveClosedCapture, settingsWarning,
// handNotice, captureRoomLow, the row of the kept start of Live, calibrationMark) each make room without dropping the notice, or are added only while
// there is room.
inline void AppendHoldNotice(WpdAgentV3Result& result) {
    for (auto& row : text::DescribeResult(ResultReason::HoldNotice)) {
        if (result.rows.size() >= kWpdAgentV3MaxRows) {
            const auto give_up = RowToGiveUp(result.rows, true);
            if (!give_up) continue;
            result.rows.erase(result.rows.begin() + static_cast<std::ptrdiff_t>(*give_up));
        }
        result.rows.push_back({std::string(row.kind), std::move(row.text)});
    }
}

inline WpdAgentV3Result EmptyResult(const records::RunId& id, ResultReason reason) {
    WpdAgentV3Result result;
    result.run_id = id.Str();
    result.choices = {WpdAgentV3Choice::Retake};
    AppendRows(result, reason);
    return result;
}

inline bool Close(WpdAgentStillPort& port) noexcept {
    try { return port.close && port.close(); }
    catch (...) { return false; }
}

inline void LogRecordingMediaRefused(const WpdAgentStillCaptureBoundaries& io, int lane,
    ProductCaptureSession session) noexcept {
    constexpr std::array<std::string_view, 2> check{
        "capture_recording_media_refused camera=CAM-A stage=check",
        "capture_recording_media_refused camera=CAM-B stage=check"};
    constexpr std::array<std::string_view, 2> recheck{
        "capture_recording_media_refused camera=CAM-A stage=recheck",
        "capture_recording_media_refused camera=CAM-B stage=recheck"};
    // Only fixed aliases and stages are logged. Failure to log cannot interrupt camera cleanup.
    try {
        if (io.log) io.log((session == ProductCaptureSession::Preflight ? check : recheck)[lane]);
    } catch (...) {}
}

// #466: the two lines that say, for a body whose shutter was handed to the transport and whose original was not saved, where its collection
// stopped and what the camera said there (WpdStillCaptureObservation). The diagnostic file keeps a line only in the shape that
// record_store::IsKeptDiagnosticLine holds: a word is lower case letters, '_' and '-', a number or an alias; a code is hexadecimal only under
// the keys `mtp` and `notice_code`; there is no list separator; a line has at most 16 words and kDiagnosticLineMaxChars characters. So the
// first line carries the fixed words and the one MTP response (`mtp`), and in the second a code is part of the name of its word
// ("read_4006=2"), cut to the room that the line has (`more=1` says that it was). Fixed words, codes and counts only: no identifier, path,
// handle, file name or text of an exception. The head `capture_pair` is on the list of kept heads.
//   step              the step of Collect that was running (WpdStillCollectStepText; `done` is a Collect that returned)
//   ready, mtp        the refusal that the camera gave to a readiness query of Collect (none, rejected with its MTP response, or transport)
//   observation       the bounded read of the notices after the failure (WpdStillFailureObservationResultText)
//   completion_wait   the wait for the completion notice of a Collect that read the image (WpdStillCompletionWaitResultText)
//   refused_<code>    the notice that the ledger refused during Collect
//   read_<code>       the notices that Collect read, by code, with their count (at most 999)
//   after_<code>, after_refused_<code>   the same for the observation after the failure
inline constexpr std::size_t kDiagnosticLineMaxWords = 16;

[[nodiscard]] inline std::string DiagnosticCodeDigits(std::uint32_t code) {
    std::array<char, 9> digits{};
    std::snprintf(digits.data(), digits.size(), "%04x", static_cast<unsigned>(code));
    return digits.data();
}

[[nodiscard]] inline std::string DescribeOriginalDetailLine(std::string_view alias, const WpdStillCaptureObservation& observation) {
    const auto& ready = observation.ready_refusal;
    std::string line = "capture_pair stage=original_detail camera=";
    line += alias;
    line += " step=";
    line += WpdStillCollectStepText(observation.collect_step);
    line += " ready=";
    line += WpdStillReadyRefusalKindText(ready.kind);
    line += " mtp=";
    line += ready.kind == WpdStillReadyRefusalKind::MtpRejected ? "0x" + DiagnosticCodeDigits(ready.mtp_response) : std::string("none");
    line += " observation=";
    line += WpdStillFailureObservationResultText(observation.failure.result);
    line += " completion_wait=";
    line += WpdStillCompletionWaitResultText(observation.completion_wait);
    return line;
}

[[nodiscard]] inline std::string DescribeOriginalNoticesLine(std::string_view alias, const WpdStillCaptureObservation& observation) {
    std::string line = "capture_pair stage=original_notices camera=";
    line += alias;
    std::size_t words = 3;
    bool cut = false;
    constexpr std::string_view more = " more=1";
    // One word and the room for `more=1` stay free, so that a line that was cut can say so and still has the shape.
    const auto add = [&](std::string token) {
        if (words + 2 > kDiagnosticLineMaxWords || line.size() + 1 + token.size() + more.size() > records::kDiagnosticLineMaxChars) {
            cut = true;
            return;
        }
        line += ' ';
        line += token;
        ++words;
    };
    const auto count_text = [](unsigned count) { return std::to_string(std::min(count, 999U)); };
    if (observation.collect_rejected_code) add("refused_" + DiagnosticCodeDigits(observation.collect_rejected_code) + "=1");
    if (observation.failure.rejected_code) add("after_refused_" + DiagnosticCodeDigits(observation.failure.rejected_code) + "=1");
    for (const auto& [code, count] : observation.collect_codes.Counts()) add("read_" + DiagnosticCodeDigits(code) + "=" + count_text(count));
    for (const auto& [code, count] : observation.failure.codes.Counts()) add("after_" + DiagnosticCodeDigits(code) + "=" + count_text(count));
    if (cut) line += more;
    return line;
}

inline void LogOriginalDetail(const WpdAgentStillCaptureBoundaries& io, std::string_view alias,
    const WpdStillCaptureObservation& observation) noexcept {
    if (!io.log) return;
    try { io.log(DescribeOriginalDetailLine(alias, observation)); } catch (...) {}
    try { io.log(DescribeOriginalNoticesLine(alias, observation)); } catch (...) {}
}

inline WpdAgentCaptureSettingsValues ReadSettings(WpdProductStillChannel& channel, const WpdStillPreflightRecord& preflight) {
    WpdAgentCaptureSettingsValues values;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto code = kProductCaptureProperties[i].code;
        values[i] = code == kProductCaptureRecordingMediaCode ? preflight.recording_media : channel.ReadCaptureSetting(code);
    }
    return values;
}

// #426: the control and the channels say "not read" with the same value.
static_assert(kWpdAgentLiveSeenNotRead == kWpdStillLiveStatusNotRead);

// #426: what a channel read last of the Live View state of its body, as a word of the capture's log.
inline std::string_view LiveSeenWord(std::uint8_t seen) noexcept {
    return seen == 1 ? "1" : seen == 0 ? "0" : seen == kWpdStillLiveStatusNotRead ? "unread" : "other";
}

// #426: when the step that owns a channel is left, on whatever way, what the channel read last of the Live View state of its body
// goes to the capture's control; for a borrowed session the log says it with the readiness answer that was taken as "not busy".
struct LiveSeenNote {
    const WpdAgentStillCaptureBoundaries& io;
    const WpdAgentStillCaptureControl& control;
    int lane;
    bool borrowed;
    std::string_view step;
    const WpdProductStillChannel* channel;
    const WpdStillPreflightRecord* report;
    ~LiveSeenNote() {
        if (!channel) return;
        const auto seen = channel->LiveStatusSeen();
        control.live_seen[static_cast<std::size_t>(lane)].store(seen);
        if (borrowed)
            LogWpdCapture(io.log, {{"stage", "live_loan"}, {"step", step}, {"camera", CaptureCameraAlias(lane)},
                {"live_seen", LiveSeenWord(seen)}, {"ready_a002", report && report->focus_answer_tolerated ? "1" : "0"}});
    }
};

// #426: the end of the camera transaction of a capture, said once: the host is told (io.transaction_ended, which gives back every
// session the capture borrowed; its failure changes nothing here) and the control then says that the worker sends nothing more to a
// body. Said when the transaction is over, and at the latest when the capture is left on any way.
class TransactionEnd final {
public:
    TransactionEnd(const WpdAgentStillCaptureBoundaries& io, const WpdAgentStillCaptureControl& control) noexcept
        : io_(io), control_(control) {}
    ~TransactionEnd() { Now(); }
    TransactionEnd(const TransactionEnd&) = delete;
    TransactionEnd& operator=(const TransactionEnd&) = delete;
    void Now() noexcept {
        if (said_) return;
        said_ = true;
        try {
            if (io_.transaction_ended) io_.transaction_ended();
        } catch (...) {}
        control_.transaction_ended.store(true);
    }

private:
    const WpdAgentStillCaptureBoundaries& io_;
    const WpdAgentStillCaptureControl& control_;
    bool said_{};
};

struct CaptureLane {
    WpdAgentStillPort port;
    std::unique_ptr<WpdProductStillChannel> channel;
    std::unique_ptr<WpdProductStillAcquisition> acquisition;
};

class CaptureApartment {
public:
    CaptureApartment() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
            throw std::runtime_error("capture worker could not initialize COM");
    }
    ~CaptureApartment() { CoUninitialize(); }
    CaptureApartment(const CaptureApartment&) = delete;
    CaptureApartment& operator=(const CaptureApartment&) = delete;
};

// The transaction of a capture, for a pair (`one_target` is -1) or for one body (`one_target` is 0 or 1: only that body is exposed). Both
// bodies get the read-only preflight either way. `failure` is set to the reason of a refusal that the steps know.
//   - A pair reads the capture settings of both bodies, keeps them in `observed` and stops before any shutter when the left/right pair rule
//     refuses them, when they changed between the preflight and the recheck, when the registration changed or when a settings write is held.
//     The approval record is read once, after the pair rule passed, into `approval_matched`; it never stops the capture (#458) and it is
//     only read, never written. The commands sent to the cameras are the same whether it matches or not.
//   - One body reads the capture settings of the target only, does not apply the pair rule, does not read the approval record and leaves
//     `observed` and `approval_matched` as they were. The other body's preflight is still opened, read and closed once (#458).
inline VerifiedStillPair CaptureStillTransaction(const WpdAgentStillCaptureRequest& request, const records::RecordRun& record,
    const records::TrustedRecordRoot& root,
    const WpdAgentStillCaptureBoundaries& io, const WpdAgentStillCaptureControl& control,
    std::optional<WpdAgentStillSettingsObservation>& observed, ResultReason& failure, bool& approval_matched, int one_target) {
    using Clock = WpdAgentStillClock;
    const auto admission = [&] {
        return !control.stop_requested.load() && !control.ending.load() && Clock::now() < request.deadline;
    };
    const auto same_registration = [&] {
        return io.current_registration_digest() == request.registration_digest && !io.settings_write_hold();
    };
    if (!same_registration()) {
        LogWpdCapture(io.log, {{"stage", "preflight"}, {"outcome", "skipped"}, {"reason", "registration_or_settings_hold"}});
        return {};
    }
    const auto open = [&](int lane, ProductCaptureSession session) {
        const auto stage = session == ProductCaptureSession::Preflight ? "preflight_open" : "recheck_open";
        try {
            auto port = io.open(request.aliases[lane], session);
            LogWpdCapture(io.log, {{"stage", stage}, {"outcome", "confirmed"}, {"camera", CaptureCameraAlias(lane)}});
            return port;
        } catch (...) {
            LogWpdCapture(io.log, {{"stage", stage}, {"outcome", "failed"}, {"camera", CaptureCameraAlias(lane)}});
            throw;
        }
    };

    // Whether a session that this transaction opened was not confirmed closed (a Close that returned false). A session that was never opened
    // (the port has no close) is not counted.
    bool session_close_unconfirmed = false;
    WpdAgentStillSettingsObservation baseline{request.registration_digest};
    const auto approved = [&] {
        try {
            const auto record = records::ReadApprovedSettings(root);
            const auto expected = WpdAgentCaptureApprovalRecord(baseline.digest, baseline.bodies[0], baseline.bodies[1]);
            return record && std::ranges::equal(*record, expected);
        } catch (...) {
            return false;
        }
    };
    std::array<WpdStillPreflightRecord, 2> baseline_reports;
    // #426: the read of a body's settings at the check refused the body's own state (Live View that went off on a lent session after
    // the read before it). The body has its own refusal then, and the rule for the pair's settings is not asked over its unread settings.
    std::array<bool, 2> settings_state_refused{};
    // Why the recheck right before the exposure refused each body (#458): only its kind and its notice code, for the result's rows.
    std::array<VerifiedStillPreflight, 2> recheck_status;
    std::array<bool, 2> recheck_refused{};
    std::array<CaptureLane, 2> lanes;
    StillPairSteps steps;
    const bool one_camera = one_target >= 0;
    steps.preflight = [&](int i, Clock::time_point) {
        VerifiedStillPreflight result;
        // The other body of a one-camera capture is opened, read and closed, but its capture settings are not read (#458).
        const bool other_body = one_camera && i != one_target;
        auto port = open(i, ProductCaptureSession::Preflight);
        auto& report = baseline_reports[i];
        bool recording_media_refused = false;
        // #466: kept outside the try so that, whatever stopped the check, it can be asked whether a command that can change what the body
        // reports was handed to its transport. The flag of the capture's control records the same for the whole capture.
        std::optional<WpdProductStillChannel> channel;
        try {
            const auto active = [&] {
                return admission() && port.owns_session() && (!port.may_continue || port.may_continue());
            };
            channel.emplace(ProductCaptureSession::Preflight, port.exchange, active, port.owns_session,
                std::span<const unsigned char>{}, &control.command_sent[static_cast<std::size_t>(i)], port.borrowed);
            // #426: what the channel read of the Live View state is kept when the reads below are left.
            const LiveSeenNote live_seen{io, control, i, port.borrowed, "check", &*channel, &report};
            (void)ReadWpdStillPreflight(*channel, active, &report);
            if (!other_body) {
                try {
                    baseline.bodies[i] = ReadSettings(*channel, report);
                } catch (const WpdStillStateRefused&) {
                    settings_state_refused[static_cast<std::size_t>(i)] = true;
                    throw;
                }
            }
            result.ready = true;
        } catch (const std::exception& error) {
            const auto refusal = ClassifyWpdStillRefusal(error);
            result.kind = refusal.kind;
            result.event_code = refusal.event_code;
            result.out_of_focus = refusal.kind == StillPreflightKind::OutOfFocus;
            if (refusal.kind == StillPreflightKind::RecordingMedia) {
                recording_media_refused = true;
                LogRecordingMediaRefused(io, i, ProductCaptureSession::Preflight);
            }
        } catch (...) {
            result.kind = StillPreflightKind::Transport;
        }
        result.closed = Close(port);
        if (!result.closed) session_close_unconfirmed = true;
        result.holds = report.holds;
        // #466 (a): a check that stopped before it handed the transport any command that can change what the body reports (the read of its
        // notices, the shutter, the read of an image) has nothing unread, whatever stopped it: a failed read of a property, a refused state
        // read before the notices, a transport that failed at the first query. Its notices count as read. A check that did read them keeps the
        // result of that read (the mark is not raised over a failed or refused notice).
        if (!result.holds.notification_read_complete && !(channel && channel->ConsequentialCommandSent()))
            result.holds.notification_read_complete = true;
        // The recording destination of the other body of a one-camera capture names the capture's reason only when that refusal stops it.
        if (recording_media_refused && !(other_body && StillOneCameraOtherMayStay(result))) failure = ResultReason::RecordingDestination;
        auto reason = std::string_view{StillPreflightKindText(result.kind)};
        if (!result.closed) reason = "close_unconfirmed";
        if (!one_camera && i == 1 && result.ready && result.closed && !baseline_reports[0].recording_media.empty() &&
            !settings_state_refused[0]) {
            observed = baseline;
            if (!WpdAgentCaptureSettingsPairAllowed(baseline.bodies[0], baseline.bodies[1])) {
                failure = ResultReason::SettingsMismatch;
                result.ready = false;
                reason = "settings_mismatch";
            } else if (!same_registration()) {
                failure = ResultReason::RegistrationOrWriteHold;
                result.ready = false;
                reason = "registration_or_settings_hold";
            } else {
                // Read once, never written, and never a reason to stop (#458): a mismatch adds a warning row to the result.
                approval_matched = approved();
            }
        }
        if (one_camera && i == one_target && result.ready && result.closed && !same_registration()) {
            failure = ResultReason::RegistrationOrWriteHold;
            result.ready = false;
            reason = "registration_or_settings_hold";
        }
        if (result.ready && result.closed)
            LogWpdCapture(io.log, {{"stage", "preflight"}, {"outcome", "confirmed"}, {"camera", CaptureCameraAlias(i)}});
        else
            LogWpdCapture(io.log, {{"stage", "preflight"}, {"outcome", "refused"}, {"camera", CaptureCameraAlias(i)}, {"reason", reason}});
        return result;
    };
    steps.prepare = [&](int i, Clock::time_point deadline) {
        auto& lane = lanes[i];
        lane.port = open(i, ProductCaptureSession::Capture);
        const auto active = [&, i, deadline] {
            const auto& body = lanes[i];
            const bool started = body.channel && body.channel->CaptureAttempted();
            return !control.ending.load() && Clock::now() < deadline && body.port.owns_session() &&
                (!body.port.may_continue || body.port.may_continue()) &&
                (started || !control.stop_requested.load());
        };
        lane.channel = std::make_unique<WpdProductStillChannel>(ProductCaptureSession::Capture,
            lane.port.exchange, active, lane.port.owns_session, baseline_reports[i].recording_media,
            &control.command_sent[static_cast<std::size_t>(i)], lane.port.borrowed);
        const auto alias = records::SafeName::Check(request.aliases[i]);
        if (!alias) return StillPairPrepared{false, {}};
        lane.acquisition = std::make_unique<WpdProductStillAcquisition>(*lane.channel, record, *alias, deadline, active);
        WpdStillPreflightRecord report;
        // #426: what the channel read of the Live View state is kept when this step is left.
        const LiveSeenNote live_seen{io, control, i, lane.port.borrowed, "recheck", lane.channel.get(), &report};
        WpdStillRefusal refusal;
        auto prepared = lane.acquisition->Prepare(&report, &refusal);
        if (!prepared.ready) {
            recheck_status[i].kind = refusal.kind;
            recheck_status[i].event_code = refusal.event_code;
            recheck_refused[i] = true;
            if (refusal.kind == StillPreflightKind::RecordingMedia) {
                failure = ResultReason::RecordingDestination;
                LogRecordingMediaRefused(io, i, ProductCaptureSession::Capture);
            }
            LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "refused"}, {"camera", CaptureCameraAlias(i)},
                {"reason", StillPreflightKindText(refusal.kind)}});
            return prepared;
        }
        bool settings_match{};
        try {
            settings_match = ReadSettings(*lane.channel, report) == baseline.bodies[i];
        } catch (const WpdStillStateRefused& error) {
            // #426: the body's own state, read with its settings (Live View that went off on a lent session): refused with its kind, as
            // a refusal of the reads before it, so that the result names the body and says what to do in the same words.
            const auto state = ClassifyWpdStillRefusal(error);
            recheck_status[i].kind = state.kind;
            recheck_status[i].event_code = state.event_code;
            recheck_refused[i] = true;
            LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "refused"}, {"camera", CaptureCameraAlias(i)},
                {"reason", StillPreflightKindText(state.kind)}});
            throw;
        } catch (...) {
            LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "failed"}, {"camera", CaptureCameraAlias(i)},
                {"reason", "read_settings"}});
            throw;
        }
        if (!settings_match) {
            failure = ResultReason::SettingsMismatch;
            LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "refused"}, {"camera", CaptureCameraAlias(i)},
                {"reason", "settings_mismatch"}});
            return StillPairPrepared{false, {}};
        }
        if (!same_registration()) {
            failure = ResultReason::RegistrationOrWriteHold;
            LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "refused"}, {"camera", CaptureCameraAlias(i)},
                {"reason", "registration_or_settings_hold"}});
            return StillPairPrepared{false, {}};
        }
        LogWpdCapture(io.log, {{"stage", "recheck"}, {"outcome", "confirmed"}, {"camera", CaptureCameraAlias(i)}});
        return prepared;
    };
    // The registration and the settings write hold are checked again right before the first shutter of the transaction, whichever body that
    // shutter is for: A for a pair (the engine sends B only after A was acknowledged, so a pair checks once, before A), the target for one
    // body. The approval record is not read here (#458).
    bool shutter_checked = false;
    steps.shutter = [&](int i) {
        if (!shutter_checked) {
            if (!same_registration()) {
                failure = ResultReason::RegistrationOrWriteHold;
                return StillShutterOutcome{};
            }
            shutter_checked = true;
        }
        return lanes[i].acquisition->Shutter();
    };
    steps.collect = [&](int i) { return lanes[i].acquisition->Collect(); };
    steps.rescue = [](int) {};
    // #466: asked by the engine only when the check of a body threw (the body could not be opened, a registration query threw).
    steps.consequential_command_sent = [&](int i) { return control.command_sent[static_cast<std::size_t>(i)].load(); };
    steps.close = [&](int i, VerifiedStillOriginal& original) {
        auto& lane = lanes[i];
        try {
            if (lane.acquisition) lane.acquisition->Finish(original);
        } catch (...) {
            original.holds.notification_read_complete = false;
            original.success = false;
        }
        const bool had_session = static_cast<bool>(lane.port.close);
        original.closed = Close(lane.port);
        if (!original.closed) {
            original.success = false;
            if (had_session) session_close_unconfirmed = true;
        }
    };
    // No caller callback runs between the two shutter attempts of a pair.
    auto pair = one_target < 0 ? CaptureStillPairShutterFirstOnce(steps, admission, request.deadline)
                               : CaptureStillOneShutterOnce(steps, one_target, admission, request.deadline, request.present);
    pair.session_close_unconfirmed = session_close_unconfirmed;
    pair.recheck = recheck_status;
    pair.recheck_refused = recheck_refused;
    for (int i = 0; i < 2; ++i) {
        if (one_target >= 0 && i != one_target) continue;   // the other body of a one-camera capture got no shutter and kept no session
        const auto shutter = pair.holds[i].shutter_uncertain ? "uncertain"
            : pair.shutter_dispatched[i] ? "acknowledged" : "not_sent";
        LogWpdCapture(io.log, {{"stage", "shutter"}, {"outcome", shutter}, {"camera", CaptureCameraAlias(i)}});
        if (pair.shutter_dispatched[i]) {
            LogWpdCapture(io.log, {{"stage", "original"}, {"camera", CaptureCameraAlias(i)},
                {"outcome", pair.originals[i].published ? "saved" : "not_saved"},
                {"close", pair.originals[i].closed ? "confirmed" : "unconfirmed"}});
            // #466: an original that was not saved says where its collection stopped (the lanes are still alive here, and Finish ran in `close`).
            if (!pair.originals[i].published && lanes[i].acquisition)
                LogOriginalDetail(io, CaptureCameraAlias(i), lanes[i].acquisition->Observation());
            // #426: on a borrowed session the body may answer "out of focus" to a readiness question after the shutter and still
            // deliver the image; the log says whether it did.
            if (lanes[i].port.borrowed && lanes[i].acquisition)
                LogWpdCapture(io.log, {{"stage", "live_loan"}, {"step", "collect"}, {"camera", CaptureCameraAlias(i)},
                    {"focus_answer", lanes[i].acquisition->Observation().focus_answered_after_shutter ? "1" : "0"}});
        }
    }
    return pair;
}

inline VerifiedStillPair CapturePair(const WpdAgentStillCaptureRequest& request, const records::RecordRun& record,
    const records::TrustedRecordRoot& root,
    const WpdAgentStillCaptureBoundaries& io, const WpdAgentStillCaptureControl& control,
    std::optional<WpdAgentStillSettingsObservation>& observed, ResultReason& failure, bool& approval_matched) {
    return CaptureStillTransaction(request, record, root, io, control, observed, failure, approval_matched, -1);
}

// A one-camera capture neither keeps the settings it read nor reads the approval record (#458).
inline VerifiedStillPair CaptureOne(const WpdAgentStillCaptureRequest& request, const records::RecordRun& record,
    const records::TrustedRecordRoot& root,
    const WpdAgentStillCaptureBoundaries& io, const WpdAgentStillCaptureControl& control, ResultReason& failure) {
    std::optional<WpdAgentStillSettingsObservation> unused_observation;
    bool unused_approval = false;
    return CaptureStillTransaction(request, record, root, io, control, unused_observation, failure, unused_approval,
        request.one_camera_target);
}

inline WpdAgentV3Measure Measure(double value) {
    if (!std::isfinite(value) || value < 0) throw std::runtime_error("invalid seam measurement");
    if (value == 0) return {"0"};
    std::array<char, 32> characters{};
    const auto parsed = std::to_chars(characters.data(), characters.data() + characters.size(), value, std::chars_format::fixed, 6);
    if (parsed.ec != std::errc{}) throw std::runtime_error("invalid seam measurement");
    std::string result(characters.data(), parsed.ptr);
    if (const auto dot = result.find('.'); dot != std::string::npos) {
        result.erase(result.find_last_not_of('0') + 1);
        if (result.back() == '.') result.pop_back();
    }
    if (!IsWpdAgentV3MeasureLexeme(result)) throw std::runtime_error("invalid seam measurement");
    return {std::move(result)};
}

// The pipe's code for a code of the record. Every code of the record has one; a code without one is a mistake of the build.
[[nodiscard]] inline WpdAgentV3WarningCode PipeWarningCodeOf(m2::WarningCode code) {
    if (const auto pipe = WpdAgentV3WarningCodeFromName(m2::WarningCodeText(code))) return *pipe;
    throw std::logic_error("a warning code of the record has no code in the pipe agreement");
}

// Said in place of a sentence that the pipe's rules do not let through (a camera name, a time of day, a path in it).
inline constexpr std::string_view kUnshowableText = "この文は表示できませんでした。記録を確かめてください";

// FitPipeTextOrEmpty (a sentence fitted to the pipe's rule for a text, or empty) is in wpd_camera_agent_v3_text.hpp, in this namespace.
// FitPipeText is the same with a fixed sentence in place of one the rules refuse, so that a warning is never lost.
[[nodiscard]] inline std::string FitPipeText(std::string text) {
    auto fitted = FitPipeTextOrEmpty(std::move(text));
    return fitted.empty() ? std::string(kUnshowableText) : fitted;
}

inline void AddWarning(WpdAgentV3Result& result, WpdAgentV3WarningCode code, std::string text) {
    if (!std::ranges::any_of(result.warnings, [&](const auto& item) { return item.code == code; }))
        result.warnings.push_back({code, FitPipeText(std::move(text))});
}

// A row of the result. A sentence the rules refuse is left out (the other rows say the rest); the list of rows has a limit.
inline void AddRow(WpdAgentV3Result& result, std::string_view kind, std::string text) {
    auto fitted = FitPipeTextOrEmpty(std::move(text));
    if (fitted.empty() || result.rows.size() >= kWpdAgentV3MaxRows) return;
    result.rows.push_back({std::string(kind), std::move(fitted)});
}

// #464 M-15: a result that offers its originals (no composite, WpdAgentV3ResultKind::OriginalsOnly) and was taken with a body turned at a
// placement that is not today's says that the originals are saved as the bodies took them, not turned as the screen showed them. One row of
// the kind "result" (rig_layout_text.hpp kResultOriginalsAsShotDraft, a draft). Today's placements, a placement with no turn, a result with a
// composite and a setup without a placement add nothing.
inline void AddOriginalsAsShotRow(WpdAgentV3Result& result, const std::optional<a0::m2::experimental::CompositePlacement>& placement) {
    if (result.kind != WpdAgentV3ResultKind::OriginalsOnly || result.images.empty() || !placement ||
        !rig_layout_text::OriginalsStandAsShot(placement->placement))
        return;
    AddRow(result, "result", std::string(rig_layout_text::kResultOriginalsAsShotDraft));
}

using PipeSentence = std::pair<WpdAgentV3WarningCode, std::string>;

// One sentence for each code: a second sentence of the same code goes after the first, joined with "。" (the agreement does not give
// a code twice).
inline void JoinSentence(std::vector<PipeSentence>& list, WpdAgentV3WarningCode code, std::string sentence) {
    const auto found = std::ranges::find(list, code, &PipeSentence::first);
    if (found == list.end()) list.emplace_back(code, std::move(sentence));
    else found->second += "。" + sentence;
}

// `estimate_button`: the Agent has the button "自動調整" (WpdAgentStillCaptureSetup::estimate_button). `revision`: the version of a composite
// remade from the saved photos (#445), 2 or more; empty for the capture's own composite.
inline void AddComposite(WpdAgentV3Result& result, const m2::SavedStillReview& saved, bool estimate_button = false,
    std::optional<std::uint32_t> revision = std::nullopt) {
    const auto& record = saved.fixed_composite_registration.value();
    const auto& capture = record.registration;
    const auto& correction = capture.photo_correction.value();
    const auto& tolerance = capture.warning_tolerance.value();
    const auto photo = WpdAgentV3PhotoCorrectionFromName(correction.outcome);
    if (!photo || saved.jpeg_bytes == 0 || saved.jpeg_bytes > kWpdAgentV3MaxCounter)
        throw std::runtime_error("verified review does not fit the capture result");
    result.record.photo_correction = *photo;
    result.record.last_resort = capture.composite_fallback.value_or("");
    const auto max = capture.gate.after.maximum_px;
    result.record.gate = WpdAgentV3Gate{max ? std::optional{Measure(*max)} : std::nullopt,
        Measure(record.limits.seam_limit_px)};
    result.record.tolerance = WpdAgentV3Tolerance{Measure(tolerance.px), tolerance.source};
    result.record.over_line = max && CompareWpdAgentV3Measures(
        result.record.gate->max_px->lexeme, result.record.gate->line_px.lexeme) > 0;
    const auto over_tolerance = max && CompareWpdAgentV3Measures(
        result.record.gate->max_px->lexeme, result.record.tolerance->px.lexeme) > 0;
    // No warning of the record is dropped. A code the agreement's rules do not let into the warnings of this result (the displacement
    // warning exactly when the largest displacement is over the tolerance, the two "not measured" warnings exactly when there is no
    // largest displacement) goes to a row of its own kind.
    using Code = WpdAgentV3WarningCode;
    const auto context = pair_review_detail::ContextOf(record);
    const auto in_warnings = [&](Code code) {
        switch (code) {
        case Code::SeamDisplacement: return over_tolerance;
        case Code::SeamUnmeasurable:
        case Code::GateNotRun: return !max;
        default: return true;
        }
    };
    std::vector<PipeSentence> sentences, notes;
    for (const auto& warning : record.warnings) {
        const auto code = PipeWarningCodeOf(warning.code);
        JoinSentence(in_warnings(code) ? sentences : notes, code, RegistrationWarningLine(warning, context));
    }
    const auto has = [&](Code code) {
        return std::ranges::any_of(sentences, [&](const auto& item) { return item.first == code; });
    };
    if (over_tolerance && !has(Code::SeamDisplacement)) sentences.emplace_back(Code::SeamDisplacement, SeamBeyondToleranceWarningText());
    if (!max && !has(Code::SeamUnmeasurable) && !has(Code::GateNotRun))
        sentences.emplace_back(Code::SeamUnmeasurable, SeamNotMeasuredWarningText());
    if (result.record.past_deadline && !has(Code::CaptureDeadline))
        sentences.emplace_back(Code::CaptureDeadline, std::string(text::kDeadlineWarning.text));
    if (!result.record.last_resort.empty() && !has(Code::GeometryLevel))
        sentences.emplace_back(Code::GeometryLevel, GeometryLevelText(capture.level, context.level_situation));
    for (auto& [code, sentence] : sentences) AddWarning(result, code, std::move(sentence));
    result.record.decision = (!result.warnings.empty() || !record.warnings.empty())
        ? WpdAgentV3RecordDecision::AcceptedWithWarnings : WpdAgentV3RecordDecision::Accepted;
    result.kind = WpdAgentV3ResultKind::Composite;
    result.choices.push_back(WpdAgentV3Choice::Output);
    result.images.push_back({WpdAgentV3ImageRole::Composite, std::nullopt, saved.jpeg_sha256,
        static_cast<std::uint32_t>(saved.jpeg_bytes)});
    result.seam_column = record.seam_column;
    AppendRows(result, *photo == WpdAgentV3PhotoCorrection::Corrected ? ResultReason::CorrectedComposite : ResultReason::Composite);
    // The result sentence is the first row and the unconfirmed row the second, before every row that the limit of the rows can drop: a result
    // that shows a composite says that the composite is unconfirmed (ADR-0050).
    AddRow(result, "unconfirmed", text::AgentUnconfirmedRowText());
    // A version remade from the saved photos says its number right after the unconfirmed row (#445).
    if (revision) {
        result.revision = revision;
        AddRow(result, "revision", text::AgentRevisionRowText(*revision));
    }
    // The sentences name the button "自動調整" only when the Agent has it: they name only what the operator app can press. The operator app's
    // result screen has no such button (it is on the live screen), so a sentence that names it says to go back to the live view first (#467).
    for (auto& line : RegistrationStatusLines(record, estimate_button, false)) AddRow(result, "registration", std::move(line));
    AddRow(result, "tolerance", WarningToleranceText(record));
    for (auto& [code, sentence] : notes) AddRow(result, "warningNote", FitPipeText(std::move(sentence)));
}

// A list of sentences of the seam view, each fitted to the pipe's rules. The list is cut at kWpdAgentV3MaxRows, as the rows of a result are
// (AddRow): what is cut stays in the record and the log, and the status line of the numbers says so when the record has more than one warning.
// `keep_empty`: an empty line stays empty (the numbers use empty lines as spaces); the other lists have none.
[[nodiscard]] inline std::vector<std::string> FitPipeLines(const std::vector<std::string>& source, bool keep_empty) {
    std::vector<std::string> fitted;
    for (const auto& line : source) {
        if (fitted.size() >= kWpdAgentV3MaxRows) break;
        fitted.push_back(keep_empty && line.empty() ? std::string{} : FitPipeText(line));
    }
    return fitted;
}

// The numbers of the seam view, fitted line by line and held to kWpdAgentV3MaxRows. The lines that are not the report's warnings (the status,
// the hand amounts, the brightness and colour ratios, and the spaces) are kept; what does not fit is dropped from the run of warnings, from its
// end. A run that is not inside `shared.lines` counts as no warnings. If the other lines alone are over the limit, the list is cut at the limit
// from its end, so that the result never has more lines than the pipe takes.
[[nodiscard]] inline std::vector<std::string> FitPipePanelLines(const SeamView& shared) {
    const auto& source = shared.lines;
    const bool run_is_inside = shared.warnings_first <= source.size() && shared.warnings_count <= source.size() - shared.warnings_first;
    const std::size_t first = run_is_inside ? shared.warnings_first : 0;
    const std::size_t count = run_is_inside ? shared.warnings_count : 0;
    const std::size_t others = source.size() - count;
    const std::size_t room = others >= kWpdAgentV3MaxRows ? 0 : kWpdAgentV3MaxRows - others;
    const std::size_t kept_warnings = std::min(count, room);
    std::vector<std::string> fitted;
    for (std::size_t index = 0; index < source.size() && fitted.size() < kWpdAgentV3MaxRows; ++index) {
        if (index >= first + kept_warnings && index < first + count) continue;
        fitted.push_back(source[index].empty() ? std::string{} : FitPipeText(source[index]));
    }
    return fitted;
}

// The answer to seamView for a saved composite (#351, #418): what the shared MakeSeamView makes of it, carried field for field with every
// sentence fitted to the pipe's rules (a sentence that the rules refuse says kUnshowableText, so that one sentence cannot make the whole answer
// unwritable). `run_id` and the digest of the JPEG are the capture result's own, so that the client shows the window only for the result it
// shows. `estimate_button`: the value that the rows of the result were made with, so that the numbers say what the result says.
// The first line of the summary is the unconfirmed sentence, the one the result's "unconfirmed" row says (the shared view puts it there and
// CheckWpdAgentV3SeamView holds it): an answer without it is not given.
// Empty when the report is not one that the window shows, when the answer would break CheckWpdAgentV3SeamView, or when anything throws: the
// window is a help to look at the picture, and a failure of it may not change the result of the capture.
[[nodiscard]] inline std::optional<WpdAgentV3SeamView> MakeSeamViewAnswer(
    const m2::SavedStillReview& saved, std::string_view run_id, bool estimate_button) noexcept {
    try {
        // The numbers say what the result rows say: the operator app's result screen has no button "自動調整" (#467).
        const auto shared = MakeSeamView(saved, estimate_button, false);
        if (!shared.usable) return std::nullopt;
        WpdAgentV3SeamView answer;
        answer.present = true;
        answer.run_id = std::string(run_id);
        answer.jpeg_sha256 = saved.jpeg_sha256;
        answer.width = shared.width;
        answer.height = shared.height;
        answer.seam.available = shared.seam_available;
        if (shared.seam_available) {
            answer.seam.column = shared.column;
            answer.seam.point = {Measure(shared.point.x), Measure(shared.point.y)};
            for (std::size_t slot = 0; slot < shared.crops.size(); ++slot) {
                const auto& crop = shared.crops[slot];
                answer.seam.crops.push_back({static_cast<WpdAgentV3SeamCropSlot>(slot), crop.left, crop.top, crop.width, crop.height,
                    crop.seam_index, FitPipeText(crop.label)});
            }
        } else {
            answer.seam.reason = FitPipeText(shared.unavailable_reason);
        }
        answer.cell = {shared.cell.width, shared.cell.height, shared.cell.gap};
        answer.title = FitPipeText(shared.title);
        answer.help = FitPipeLines(shared.help, false);
        answer.summary = FitPipeLines(shared.summary, false);
        answer.lines = FitPipePanelLines(shared);
        const auto& labels = shared.labels;
        answer.labels = {FitPipeText(labels.open), FitPipeText(labels.fit), FitPipeText(labels.actual), FitPipeText(labels.twice),
            FitPipeText(labels.to_seam), FitPipeText(labels.seam_show), FitPipeText(labels.seam_hide), FitPipeText(labels.crops),
            FitPipeText(labels.crops_back)};
        const auto& notices = shared.notices;
        answer.notices = {FitPipeText(notices.initial), FitPipeText(notices.seam_shown), FitPipeText(notices.seam_hidden),
            FitPipeText(notices.crops_shown), FitPipeText(notices.crops_back), FitPipeText(notices.crops_unavailable)};
        if (CheckWpdAgentV3SeamView(answer) != nullptr) return std::nullopt;
        return answer;
    } catch (...) {
        return std::nullopt;
    }
}

inline ResultReason CompositionRefusal(const std::optional<m2::FixedCompositeSkip>& skip) {
    using Skip = m2::FixedCompositeSkip;
    if (skip == Skip::condition_absent || skip == Skip::condition_invalid ||
        skip == Skip::profile_absent || skip == Skip::profile_differs) return ResultReason::NoCondition;
    return ResultReason::CoverageShort;
}

// The Agent's one call of the composite writer: the capture, the remake (#445) and the preview of a remake (#446) all come here, so that the
// wide call stays one. `assembled_only`: the request the writer would be given is stored there and nothing is written (the preview); it points
// into the condition of `request`, which must outlive it.
[[nodiscard]] inline PairCompositeOutcome ComposeAgentPair(const WpdAgentStillCaptureRequest& request,
    const m2::StillReviewRequest& parameters, m2::StillReviewRequest* assembled_only = nullptr) {
    // Held in a name before it is returned: the caller source test tells a call from a definition by the character before the name.
    PairCompositeOutcome outcome = ComposePairWithSelection(request.setup.selection, parameters, std::nullopt,
        request.setup.position, true, agent_live_takes_photo_correction, assembled_only);
    return outcome;
}

// ---- The remake of a saved composite from its two photos (#445) ----

// The root of the hand amount of a pair capture's composite (design 3), read from its verified record and from the setup the capture was made
// with. Empty for a composite the hand adjustment is not offered for: the levels g1 to g3, a position set by hand without the hand base of the
// frozen view, a correction from the photos without its position, and a g4 whose condition is not the setup's.
[[nodiscard]] inline std::optional<WpdAgentResultRoot> ResultRootOf(const m2::SavedFixedCompositeRegistration& record,
    const WpdAgentStillCaptureSetup& setup) {
    using Source = m2::ConfirmedPositionSource;
    const auto& capture = record.registration;
    const auto level = capture.level.level;
    const auto plain = [](const m2::RegisteredMapping& mapping) { return m2::RegisteredMapping{mapping.pose, mapping.surface, std::nullopt}; };
    // Row 1: the position corrected from the photos.
    if (level == m2::GeometryLevel::photo_corrected) {
        if (!capture.photo_correction || !capture.photo_correction->corrected_mapping) return std::nullopt;
        return WpdAgentResultRoot{WpdAgentResultRootKind::photo_corrected, plain(*capture.photo_correction->corrected_mapping), {},
            Source::after_capture};
    }
    const auto& given = capture.confirmed_position;
    // Row 2: a position set by hand, on the hand base of the live view that the capture froze. Without that base nothing close is used.
    if (given && given->source == Source::manual) {
        if (!setup.hand_base || !given->base_source || !given->manual_entered || *given->base_source == Source::manual) return std::nullopt;
        return WpdAgentResultRoot{WpdAgentResultRootKind::hand, plain(*setup.hand_base), *given->manual_entered, *given->base_source};
    }
    // Row 3: a position not set by hand that the composite was made with.
    if (given && level == m2::GeometryLevel::confirmed)
        return WpdAgentResultRoot{WpdAgentResultRootKind::confirmed, plain(given->mapping), {}, given->source};
    // Row 4: the condition's own position, of the condition the capture composed with.
    if (level == m2::GeometryLevel::g4) {
        const auto* condition = setup.selection.loaded
            ? std::get_if<m2::LoadedFixedCompositeConditionV3>(&*setup.selection.loaded) : nullptr;
        if (!condition || condition->file_sha256 != record.condition_sha256) return std::nullopt;
        return WpdAgentResultRoot{WpdAgentResultRootKind::condition, plain(ConditionOwnConfirmedPosition(*condition).mapping), {},
            Source::fixed_condition};
    }
    return std::nullopt;
}

// What the remake of a capture's composite keeps of that capture: its request and the writer's parameters as the capture gave them (before the
// call), its run folder, its result before the composite was added, the sizes of its originals and its report (the stages that are copied).
struct RemakeFirst {
    WpdAgentStillCaptureRequest request;
    m2::StillReviewRequest parameters;
    records::RecordRun run;
    WpdAgentV3Result before_composite;
    std::uint64_t camera_a_bytes{}, camera_b_bytes{};
    m2::PriorCaptureStages prior;
    std::function<void(std::string_view)> log;
};

// The name of the intent record of a version: revision-0002 ... revision-0999.
[[nodiscard]] inline std::string RevisionIntentStem(records::ReviewRevisionNumber revision) {
    const auto digits = std::to_string(revision.Value());
    return "revision-" + std::string(digits.size() < 4 ? 4 - digits.size() : 0, '0') + digits;
}

// The folder of a version, made exclusively, and then its intent record. Nothing is written when the folder is there already; a folder that was
// made stays when the record cannot be written (its number is used either way). Never throws.
[[nodiscard]] inline WpdAgentRemakePrepared PrepareRemake(const records::RecordRun& run, records::ReviewRevisionNumber revision,
    const std::vector<unsigned char>& intent) noexcept {
    try {
        if (!records::CreateRevisionReviewExclusive(run, revision)) return WpdAgentRemakePrepared::exists;
    } catch (...) {
        return WpdAgentRemakePrepared::failed;
    }
    try {
        const auto stem = records::SafeName::Check(RevisionIntentStem(revision));
        if (!stem) return WpdAgentRemakePrepared::failed;
        records::CreateRunPart(run, records::RunPart::state);
        records::WriteRunFileExclusive(run, records::RunPart::state, std::nullopt, *stem, records::FileSuffix::json, intent);
        return WpdAgentRemakePrepared::created;
    } catch (...) {
        return WpdAgentRemakePrepared::failed;
    }
}

// The capture's report is still the one the capture verified, with the same originals named in it. False when it cannot be read.
[[nodiscard]] inline bool PriorReportIntact(const RemakeFirst& first) noexcept {
    try {
        const auto again = m2::LoadSavedStillReview(first.prior.report);
        return again.report_sha256 == first.prior.report_sha256 && again.camera_a_sha256 == first.parameters.camera_a_sha256 &&
            again.camera_b_sha256 == first.parameters.camera_b_sha256 && again.camera_a_bytes == first.camera_a_bytes &&
            again.camera_b_bytes == first.camera_b_bytes;
    } catch (...) {
        return false;
    }
}

// Whole milliseconds for the log line of a remake; "none" for a value that is not there.
[[nodiscard]] inline std::string RemakeMilliseconds(std::optional<double> value) {
    if (!value || !std::isfinite(*value) || *value < 0) return "none";
    return std::to_string(std::llround(*value));
}

// The time of a remake for the log (no run id, no path, no measured position): the whole call, the writer's composite and its seam gate.
[[nodiscard]] inline std::string RemakeTimeLine(std::uint32_t revision, double total_ms, const m2::StillReviewResult* review) {
    std::optional<double> gate;
    if (review && review->registration_milliseconds)
        gate = review->registration_milliseconds->stage[static_cast<std::size_t>(m2::ReviewStage::gate)];
    return "pair_review_revision_ms revision=" + std::to_string(revision) + " total_ms=" + RemakeMilliseconds(total_ms) +
        " composite_ms=" + RemakeMilliseconds(review ? std::optional<double>{review->blend_milliseconds} : std::nullopt) +
        " gate_ms=" + RemakeMilliseconds(gate);
}

// The capture's request and the writer's parameters of a remake with `position` (#445): the position, the deadline, the output folder and the
// capture's own report as the stages to copy (the estimate is never run again). The one place where the request of a remake is made: the
// remake and its preview (#446) both take it from here.
struct RemakeCall {
    WpdAgentStillCaptureRequest request;
    m2::StillReviewRequest parameters;
};
[[nodiscard]] inline RemakeCall RemakeCallOf(const RemakeFirst& first, const m2::ConfirmedPosition& position,
    WpdAgentStillClock::time_point deadline, const std::filesystem::path& directory) {
    RemakeCall call{first.request, first.parameters};
    call.request.setup.position = position;
    call.request.deadline = deadline;
    call.parameters.output_directory = directory;
    call.parameters.deadline = deadline;
    call.parameters.prior_stages = first.prior;
    return call;
}

// The request the remake with `position` gives the writer, for its preview (#446): the remake's own call with no output folder (the preview
// does not look at it), made by the Agent's one call of the writer with nothing written. Held with its call, into whose condition it points;
// never moved. Throws RemakePreviewUnavailable (internal) when no registered composite would be made.
struct RemakePreviewCall {
    RemakeCall call;
    m2::StillReviewRequest assembled;
};
[[nodiscard]] inline std::unique_ptr<const RemakePreviewCall> RemakePreviewCallOf(const RemakeFirst& first,
    const m2::ConfirmedPosition& position) {
    auto preview = std::make_unique<RemakePreviewCall>(RemakePreviewCall{
        RemakeCallOf(first, position, WpdAgentStillClock::now() + std::chrono::seconds{180}, std::filesystem::path{}), {}});
    const auto outcome = ComposeAgentPair(preview->call.request, preview->call.parameters, &preview->assembled);
    if (outcome.skip || !preview->assembled.fixed_composite_registration || !preview->assembled.prior_stages)
        throw m2::RemakePreviewUnavailable(m2::RemakePreviewFailure::internal, "remake preview: the remake's request cannot be made");
    return preview;
}

// Version `revision` of the capture's composite, made again from the two saved photos with `position` (#445): the request of RemakeCallOf for
// the version's folder and the deadline. No camera, no hold and no live view is touched, the capture's report is not given to the live view,
// and only the version's folder is written (by the writer). The saved composite is verified as the capture's is, and the result is the
// capture's result before its composite with this composite and its version. Never throws.
[[nodiscard]] inline WpdAgentRemakeOutcome RemakeAgentPair(const RemakeFirst& first, records::ReviewRevisionNumber revision,
    const m2::ConfirmedPosition& position, WpdAgentStillClock::time_point deadline) noexcept {
    WpdAgentRemakeOutcome outcome;
    const auto started = WpdAgentStillClock::now();
    const auto elapsed_ms = [&] {
        return std::chrono::duration<double, std::milli>(WpdAgentStillClock::now() - started).count();
    };
    const auto say = [&](std::string_view outcome_code, std::string_view reason) {
        try { LogWpdCapture(first.log, {{"stage", "revision"}, {"outcome", outcome_code}, {"reason", reason}}); } catch (...) {}
    };
    std::filesystem::path directory;
    try {
        directory = records::RevisionReviewPath(first.run, revision);
        const auto call = RemakeCallOf(first, position, deadline, directory);
        const auto& request = call.request;
        PairCompositeOutcome review;
        try {
            review = ComposeAgentPair(request, call.parameters);
        } catch (...) {
            outcome.end = PriorReportIntact(first) ? WpdAgentRemakeEnd::composite_unavailable : WpdAgentRemakeEnd::prior_changed;
            say("failed", outcome.end == WpdAgentRemakeEnd::prior_changed ? "prior_changed" : "composite_unavailable");
            try { (void)RemoveReportlessComposite(directory); } catch (...) {}
            return outcome;
        }
        try { if (first.log) first.log(RemakeTimeLine(revision.Value(), elapsed_ms(), review.review ? &*review.review : nullptr)); } catch (...) {}
        if (!review.review) {
            outcome.end = WpdAgentRemakeEnd::composite_unavailable;
            say("skipped", "composite_unavailable");
            return outcome;
        }
        const auto report_path = directory / "uncalibrated-review.json";
        const auto jpeg_path = directory / "uncalibrated-review.jpg";
        if (review.review->report != report_path || review.review->jpeg != jpeg_path)
            throw std::runtime_error("review writer returned an unexpected artifact");
        const auto saved = m2::LoadSavedStillReview(report_path);
        if (saved.pair_id != first.request.id.Str() || saved.jpeg != jpeg_path || saved.jpeg_sha256 != review.review->sha256 ||
            saved.camera_a_original != first.parameters.camera_a_original || saved.camera_b_original != first.parameters.camera_b_original ||
            saved.camera_a_sha256 != first.parameters.camera_a_sha256 || saved.camera_b_sha256 != first.parameters.camera_b_sha256 ||
            saved.camera_a_bytes != first.camera_a_bytes || saved.camera_b_bytes != first.camera_b_bytes) {
            throw std::runtime_error("review report failed verification");
        }
        auto result = first.before_composite;
        AddComposite(result, saved, request.setup.estimate_button, revision.Value());
        outcome.seam_view = MakeSeamViewAnswer(saved, result.run_id, request.setup.estimate_button);
        outcome.result = std::move(result);
        outcome.end = WpdAgentRemakeEnd::saved;
        say("saved", "none");
    } catch (...) {
        outcome.result.reset();
        outcome.seam_view.reset();
        outcome.end = WpdAgentRemakeEnd::composite_unavailable;
        say("failed", "save_unavailable");
        try { if (!directory.empty()) (void)RemoveReportlessComposite(directory); } catch (...) {}
    }
    return outcome;
}

// The placement that a report of this capture carries: the composite placement of the setup when the report must say it (a placement that
// is not today's, a provisional condition, or a record that could not be read), else nothing, as a report always was.
[[nodiscard]] inline std::optional<m2::CompositePlacement> ReportedPlacementOf(const std::optional<m2::CompositePlacement>& composite) {
    return m2::NeedsPlacementInReport(composite) ? composite : std::nullopt;
}

// The condition and the photographs in the order of the two cameras (CAM-A first), for the code that reads them by alias (the tilt against
// the mat): the selection's condition holds its two projections in the order of the picture (the left frame first), so with a placement that
// has the camera B at the left the two are exchanged back through ToRegistered. With today's placement it is the selection itself.
[[nodiscard]] inline m2::FixedCompositeSelection AliasOrderSelectionOf(const m2::FixedCompositeSelection& selection,
    const std::optional<m2::CompositePlacement>& composite) {
    m2::FixedCompositeSelection copy = selection;
    if (!composite || !copy.loaded || m2::RegisteredIndexAt(composite->placement, m2::RigSide::left) == 0) return copy;
    if (auto* v3 = std::get_if<m2::LoadedFixedCompositeConditionV3>(&*copy.loaded)) {
        using Projection = std::remove_cvref_t<decltype(v3->profile.parameters.camera_a)>;
        const auto in_order = m2::ToRegistered(composite->placement,
            std::array<Projection, 2>{v3->profile.parameters.camera_a, v3->profile.parameters.camera_b});
        v3->profile.parameters.camera_a = in_order[0];
        v3->profile.parameters.camera_b = in_order[1];
    }
    return copy;
}

// What the remake needs of a pair capture whose composite was saved and verified: made at the end of Compose, from the request and the writer's
// parameters that the capture used, its run, its result before the composite and the verified report. Empty when it cannot be made (the hand
// adjustment is then not offered for the result); never throws. `placement_refused`, when given, is set when the basis was refused because the
// saved report does not say the placement or the condition of the capture (the result then says that the composite cannot be made again).
[[nodiscard]] inline std::optional<WpdAgentRemakeBasis> RemakeBasisOf(const WpdAgentStillCaptureRequest& request,
    const records::RecordRun& run, const m2::StillReviewRequest& parameters, const WpdAgentV3Result& before_composite,
    const m2::SavedStillReview& saved, const std::function<void(std::string_view)>& log, bool* placement_refused = nullptr) noexcept {
    try {
        if (!saved.fixed_composite_registration || saved.report_sha256.empty() || !request.setup.selection.loaded ||
            !std::holds_alternative<m2::LoadedFixedCompositeConditionV3>(*request.setup.selection.loaded))
            return std::nullopt;
        const auto& record = *saved.fixed_composite_registration;
        // The remake draws with the placement and the condition of the capture: the saved report must say the placement of the setup and the
        // condition that the setup holds. When they differ nothing is remade (the originals stay available), and nothing is written.
        const auto& loaded = std::get<m2::LoadedFixedCompositeConditionV3>(*request.setup.selection.loaded);
        if (!(saved.placement == ReportedPlacementOf(request.setup.composite_placement)) || record.condition_sha256 != loaded.file_sha256) {
            if (log) log("remake_basis refused reason=placement_differs");
            if (placement_refused) *placement_refused = true;
            return std::nullopt;
        }
        auto first = std::make_shared<const RemakeFirst>(RemakeFirst{request, parameters, run, before_composite, saved.camera_a_bytes,
            saved.camera_b_bytes, m2::PriorCaptureStages{parameters.output_directory / "uncalibrated-review.json", saved.report_sha256}, log});
        WpdAgentRemakeBasis basis;
        basis.run_id = request.id.Str();
        basis.root = ResultRootOf(record, request.setup);
        basis.condition_sha256 = record.condition_sha256;
        basis.provisional = request.setup.composite_placement && request.setup.composite_placement->provisional;
        basis.prior_report_sha256 = saved.report_sha256;
        basis.given = record.registration.confirmed_position;
        basis.condition = std::shared_ptr<const m2::LoadedFixedCompositeConditionV3>(first,
            &std::get<m2::LoadedFixedCompositeConditionV3>(*first->request.setup.selection.loaded));
        basis.prepare = [first](records::ReviewRevisionNumber revision, const std::vector<unsigned char>& intent) {
            return PrepareRemake(first->run, revision, intent);
        };
        basis.compose = [first](records::ReviewRevisionNumber revision, const m2::ConfirmedPosition& position,
            WpdAgentStillClock::time_point deadline) { return RemakeAgentPair(*first, revision, position, deadline); };
        // The preview (#446): the remake's request for the position, with nothing written; the photos are read only by the load.
        basis.load_preview = [first](const m2::ConfirmedPosition& position) -> WpdAgentPreviewSource {
            const auto preview = RemakePreviewCallOf(*first, position);
            return m2::LoadRemakePreviewSource(preview->assembled);
        };
        basis.draw_preview = [first](const WpdAgentPreviewSource& source, const m2::ConfirmedPosition& position,
            std::span<const m2::RasterRect> rects, unsigned threads) -> WpdAgentPreviewDrawing {
            if (!source)
                throw m2::RemakePreviewUnavailable(m2::RemakePreviewFailure::internal, "remake preview: no source is held");
            const auto preview = RemakePreviewCallOf(*first, position);
            auto drawn = m2::DrawRemakePreview(*source, preview->assembled, rects, threads);
            const auto shape = m2::DescribeRemakePreviewSource(*source);
            WpdAgentPreviewDrawing drawing;
            drawing.regions = std::move(drawn.regions);
            drawing.photo_correction_may_differ = drawn.photo_correction_may_differ;
            drawing.times = drawn.times;
            drawing.width = shape.width;
            drawing.height = shape.height;
            drawing.held_bytes = shape.held_bytes;
            return drawing;
        };
        return basis;
    } catch (...) {
        return std::nullopt;
    }
}

// `seam_view`: the one place where the answer to seamView of the saved composite is made (the end of the saved branch below); it stays empty
// for every other end. `remake`: given by a pair capture only; set to what the remake of the saved composite needs (#445).
inline void Compose(const WpdAgentStillCaptureRequest& request, const records::RecordRun& run,
    const VerifiedStillPair& pair, WpdAgentV3Result& result, std::optional<WpdAgentV3SeamView>& seam_view,
    const WpdAgentStillCaptureBoundaries& io, std::optional<WpdAgentRemakeBasis>* remake = nullptr) {
    if (!request.setup.selection.loaded ||
        !std::holds_alternative<m2::LoadedFixedCompositeConditionV3>(*request.setup.selection.loaded)) {
        if (request.setup.placement_uncovered) {
            // The condition was read; none can be made for this placement. The rows and the choice have the kinds of the rows below.
            LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "skipped"}, {"reason", "layout_uncovered"}});
            result.rows.push_back({"result", std::string(rig_layout_text::kResultPlacementUncoveredDraft)});
            result.rows.push_back({"calibrate", std::string(rig_layout_text::kResultPlacementUncoveredNextDraft)});
            result.choices.push_back(WpdAgentV3Choice::Calibrate);
            return;
        }
        LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "skipped"}, {"reason", "no_condition"}});
        AppendRows(result, ResultReason::NoCondition);
        result.choices.push_back(WpdAgentV3Choice::Calibrate);
        return;
    }
    LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "started"}});
    records::CreateRunPart(run, records::RunPart::review);
    m2::StillReviewRequest parameters;
    parameters.camera_a_original = pair.originals[0].path;
    parameters.camera_b_original = pair.originals[1].path;
    parameters.camera_a_sha256 = pair.originals[0].sha256;
    parameters.camera_b_sha256 = pair.originals[1].sha256;
    parameters.output_directory = run.Path() / "review";
    parameters.pair_id = request.id.Str();
    parameters.geometry = request.setup.geometry;
    parameters.deadline = request.deadline;
    // The placement of the cameras of this capture (fixed when the view froze). The originals stay in the order of the cameras.
    parameters.placement = request.setup.composite_placement;
    try {
        const auto review = ComposeAgentPair(request, parameters);
        if (!review.review) {
            const auto reason = CompositionRefusal(review.skip);
            LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "skipped"},
                {"reason", reason == ResultReason::NoCondition ? "no_condition" : "coverage_short"}});
            AppendRows(result, reason);
            if (reason == ResultReason::NoCondition) result.choices.push_back(WpdAgentV3Choice::Calibrate);
            return;
        }
        const auto report_path = parameters.output_directory / "uncalibrated-review.json";
        const auto jpeg_path = parameters.output_directory / "uncalibrated-review.jpg";
        if (review.review->report != report_path || review.review->jpeg != jpeg_path)
            throw std::runtime_error("review writer returned an unexpected artifact");
        const auto saved = m2::LoadSavedStillReview(report_path);
        if (saved.pair_id != request.id.Str() || saved.jpeg != jpeg_path || saved.jpeg_sha256 != review.review->sha256 ||
            saved.camera_a_original != pair.originals[0].path || saved.camera_b_original != pair.originals[1].path ||
            saved.camera_a_sha256 != pair.originals[0].sha256 || saved.camera_b_sha256 != pair.originals[1].sha256 ||
            saved.camera_a_bytes != pair.originals[0].bytes || saved.camera_b_bytes != pair.originals[1].bytes) {
            throw std::runtime_error("review report failed verification");
        }
        auto next = result;
        AddComposite(next, saved, request.setup.estimate_button);
        // A composite made with a condition that was not calibrated for the placement says so, in a row after the others.
        if (request.setup.composite_placement && request.setup.composite_placement->provisional)
            AddRow(next, "uncalibratedLayout", std::string(rig_layout_text::kResultNotCalibratedRow));
        if (remake) {
            bool placement_refused = false;
            *remake = RemakeBasisOf(request, run, parameters, result, saved, io.log, &placement_refused);
            // The composite cannot be made again with the hand adjustment; the originals and this composite stay and can be output.
            if (placement_refused) AddRow(next, "remakeRefused", std::string(rig_layout_text::kRemakeRefusedDraft));
        }
        result = std::move(next);
        if (io.verified_review) io.verified_review(*saved.fixed_composite_registration);
        // Made last, from the verified report and the result's own run id, with the value the rows of the result were made with.
        seam_view = MakeSeamViewAnswer(saved, result.run_id, request.setup.estimate_button);
        LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "saved"}});
    } catch (...) {
        seam_view.reset();
        LogWpdCapture(io.log, {{"stage", "merge"}, {"outcome", "failed"}, {"reason", "save_unavailable"}});
        try { (void)RemoveReportlessComposite(parameters.output_directory); } catch (...) {}
        AppendRows(result, ResultReason::SaveUnavailable);
    }
}

// A calibration shot's end (stage 4): what the flow is told and what the desk keeps. complete: both originals verified and published,
// camera side complete, no hold, no stop (the same test as may_restart). stopped_after_originals: the drawing's shot only, both originals verified,
// and only the deadline or a hold stands. Anything else: failed, and the result is a calibration failure (kind none, choices empty, the
// stage 3 rows of the failure). The capture never restarts Live for a calibration purpose (may_restart false): the flow says when.
// Called after the rows of the capture's end are in the result, for a calibration purpose only.
inline void EndCalibrationShot(const WpdAgentStillCaptureRequest& request, const records::RecordRun& run, const VerifiedStillPair& pair,
    bool hold_up, WpdAgentStillCaptureControl& control, WpdAgentStillCaptureCompletion& completion) {
    auto& result = completion.result;
    WpdAgentCalibrationShot shot;
    shot.purpose = request.purpose;
    shot.registration_digest = request.registration_digest;
    shot.setup = request.setup;
    const auto& loaded = request.setup.selection.loaded;
    if (loaded && std::holds_alternative<m2::LoadedFixedCompositeConditionV3>(*loaded))
        shot.condition_sha256 = std::get<m2::LoadedFixedCompositeConditionV3>(*loaded).file_sha256;
    else if (request.setup.placement_uncovered) shot.condition_sha256 = request.setup.uncovered_condition_sha256;
    shot.past_deadline = result.record.past_deadline;
    shot.hold_up = hold_up;
    const bool stopped = control.stop_requested.load() || control.ending.load();
    const auto verified = [&](std::size_t i) {
        const auto& original = pair.originals[i];
        return original.success && original.published && !original.sha256.empty() && original.bytes > 0;
    };
    const bool both = pair.published && verified(0) && verified(1);
    if (both && !stopped && !hold_up && pair.complete && result.camera_side == CameraSide::Complete) {
        shot.end = WpdAgentCalibrationShotEnd::complete;
    } else if (both && !stopped && request.purpose == WpdAgentCapturePurpose::calibration_drawing &&
        (result.camera_side == CameraSide::Deadline || (hold_up && result.camera_side == CameraSide::Complete))) {
        shot.end = WpdAgentCalibrationShotEnd::stopped_after_originals;
    } else {
        shot.end = WpdAgentCalibrationShotEnd::failed;
    }
    if (shot.end == WpdAgentCalibrationShotEnd::failed) {
        MakeCalibrationShotFailure(result);
        if (pair.published) {
            // The originals were saved, so no sentence of a failure before the shutter applies: only the deadline and the hold are said.
            result.rows.clear();
            if (result.record.past_deadline) AppendRows(result, ResultReason::Deadline);
            if (hold_up) AppendHoldNotice(result);
        }
    } else {
        shot.run = run;
        for (std::size_t i = 0; i < shot.originals.size(); ++i) {
            const auto& original = pair.originals[i];
            shot.originals[i] = {request.aliases[i], original.path, original.sha256, original.bytes};
        }
    }
    // #466 (draft): the next step in the rows (a failure, a deadline, a hold) is said with the buttons of the calibration screen.
    capture_stage_text::AdaptRowsToCalibrationShotDraft(result.rows);
    completion.may_restart = false;
    completion.mat_tilt_sources.clear();
    completion.calibration = std::move(shot);
}

// The mark of a one-camera capture: one file in the folder `state` of its run, with the body that was asked for. It is written before the
// first command is sent, so that a reader of the run folder can tell it from a pair (a one-camera run holds the original of one body only).
inline constexpr std::string_view kOneCameraRecordStem = "one-camera";

[[nodiscard]] inline std::string OneCameraRecordText(int target) {
    return "{\"state\":\"OneCameraCapture\",\"camera\":\"" + std::string(CaptureCameraAlias(target)) + "\"}\n";
}

// Writes the mark in the run, once (the store refuses a name that is there). False when it could not be written; nothing is thrown.
[[nodiscard]] inline bool WriteOneCameraRecord(const records::RecordRun& run, int target) noexcept {
    try {
        const auto stem = records::SafeName::Check(kOneCameraRecordStem);
        if (!stem) return false;
        const auto text = OneCameraRecordText(target);
        records::CreateRunPart(run, records::RunPart::state);
        records::WriteRunFileExclusive(run, records::RunPart::state, std::nullopt, *stem, records::FileSuffix::json,
            std::vector<unsigned char>(text.begin(), text.end()));
        return true;
    } catch (...) {
        return false;
    }
}

// Whether a capture that stopped at its checks keeps the one start of Live View for its result, as a completed capture does (#456). It does
// only when no shutter was handed to the transport for either body (a shutter whose dispatch threw counts as handed: the engine records it as
// dispatched and uncertain), no hold was raised, no stop was requested and every session the capture opened was confirmed closed. A capture
// that sent, or may have sent, a shutter keeps the rule of the completed capture alone (it keeps the start only when it completed).
[[nodiscard]] inline bool StoppedAtChecksKeepsLive(const VerifiedStillPair& pair, HeldPairCaptureResult held, bool hold_up,
    const WpdAgentStillCaptureControl& control) {
    return (held == HeldPairCaptureResult::completed || held == HeldPairCaptureResult::unsent_marks_released) && !hold_up &&
        !control.stop_requested.load() && !control.ending.load() && !control.close_unconfirmed.load() && !pair.session_close_unconfirmed && !pair.shutter_dispatched[0] && !pair.shutter_dispatched[1] &&
        !pair.holds[0].shutter_uncertain && !pair.holds[1].shutter_uncertain && !pair.complete && !pair.published;
}

// The rows that say, for each body that the check before the exposure (or the recheck right before the shutter) refused, why it did (#458).
// They follow the row of the reason, so that a capture that stopped at its checks is no longer a bare "stopped" for the operator. Added only
// when the capture stopped for a reason that names no body (StoppedBeforeCapture) or for the recording destination (whose own row does not
// say what the other body answered), and only when no shutter was handed to the transport, so a capture that was exposed never gets one. The
// sentences are the shared ones of the development window (still_preflight_text.hpp); a body whose refusal has no row of its own (a
// settings refusal, the recording destination) gets none. A sentence that the pipe's rules refuse is left out by AddRow.
// `covered[i]`: body i already has a row of its own in this result (the rows of a mark kept for what the Agent remembers, AddQuietHoldRows), so
// it gets no second one; the other body's refusal is still said (#466).
inline void AddCheckRefusalRows(WpdAgentV3Result& result, const VerifiedStillPair& pair, ResultReason reason,
    const std::optional<m2::CompositePlacement>& composite = std::nullopt, const std::array<bool, 2>& covered = {}) {
    if (reason != ResultReason::StoppedBeforeCapture && reason != ResultReason::RecordingDestination) return;
    if (pair.complete || pair.published || pair.shutter_dispatched[0] || pair.shutter_dispatched[1] ||
        pair.holds[0].shutter_uncertain || pair.holds[1].shutter_uncertain) return;
    std::array<const VerifiedStillPreflight*, 2> refused{};
    for (std::size_t i = 0; i < refused.size(); ++i) {
        if (covered[i]) continue;
        // The other body of a one-camera capture whose own state was set aside did not stop the capture and gets no row (#458).
        if (pair.preflight_tolerated[i]) continue;
        if (pair.preflight_checked[i] && !(pair.preflight[i].ready && pair.preflight[i].closed)) refused[i] = &pair.preflight[i];
        else if (pair.recheck_refused[i]) refused[i] = &pair.recheck[i];
    }
    // The words and the kinds of the rows follow the place each body stands in now (with today's placement they are the words of always).
    // The rows go through the pipe, whose displayed sentences never name an alias (AddRow would leave such a row out), so the words are plain.
    const auto placement = composite ? composite->placement : m2::RigPlacement{};
    still_preflight_text::BodyRowNames names;
    names.words = rig_layout_text::BodyCameraWords(placement, rig_layout_text::RigWordForm::plain);
    for (std::size_t i = 0; i < names.kinds.size(); ++i) names.kinds[i] = std::string(rig_layout_text::RefusalRowKindOf(placement, i));
    for (auto& row : still_preflight_text::AgentRefusalRows(refused, names)) AddRow(result, row.kind, std::move(row.text));
}

// #466. Whether nothing that can change what the body `alias` reports was handed to its transport during this capture (the order of
// `aliases` is the order of the control's flags). An alias that is not one of the two says no.
[[nodiscard]] inline bool NothingSentTo(const WpdAgentStillCaptureControl& control, const std::vector<std::string>& aliases,
    std::string_view alias) noexcept {
    for (std::size_t i = 0; i < aliases.size() && i < control.command_sent.size(); ++i)
        if (aliases[i] == alias) return !control.command_sent[i].load();
    return false;
}

// #466: the capture core said, for every body that was exposed, that its shutter made no photograph (CaptureNoPhotograph), no original was
// published, and nothing is left: the rows then give each body's reason and the checks to make (a draft: capture_stage_text.hpp
// DescribeNoPhotographBodyDraft). A body that was exposed and has no stated reason, or no body exposed, gives nothing and the caller says the
// sentence of an unknown cause. The words follow the place each body stands in now, as AddCheckRefusalRows does.
inline bool AddNoPhotographRows(WpdAgentV3Result& result, const VerifiedStillPair& pair,
    const std::optional<m2::CompositePlacement>& composite = std::nullopt) {
    std::array<std::optional<text::NoPhotographReason>, 2> reasons;
    bool any = false;
    for (std::size_t i = 0; i < reasons.size(); ++i) {
        // A body that was not exposed has no photograph to explain, and a body whose original was published has one.
        if (!pair.shutter_dispatched[i] || pair.originals[i].published) continue;
        switch (pair.holds[i].no_photograph) {
        case CaptureNoPhotograph::out_of_focus: reasons[i] = text::NoPhotographReason::OutOfFocus; break;
        case CaptureNoPhotograph::no_photograph_notice: reasons[i] = text::NoPhotographReason::NoPhotographNotice; break;
        case CaptureNoPhotograph::none: return false;
        }
        any = true;
    }
    if (!any) return false;
    const auto placement = composite ? composite->placement : m2::RigPlacement{};
    const auto words = rig_layout_text::BodyCameraWords(placement, rig_layout_text::RigWordForm::plain);
    AddRow(result, "result", std::string(text::kNoPhotographKnownDraft));
    for (std::size_t i = 0; i < reasons.size(); ++i) {
        if (!reasons[i]) continue;
        AddRow(result, rig_layout_text::RefusalRowKindOf(placement, i), text::DescribeNoPhotographBodyDraft(*reasons[i], words[i]));
    }
    return true;
}

// #466: a hold remains and the only reason is that the shutter was acknowledged and no original was saved (HoldKeptReason:
// no_original_unexplained). For each body that was exposed and has no original: what reached the Agent, in one row (with "out of focus" when
// the body answered that right after the shutter), then the steps of the hold once, for the bodies named (a draft: capture_stage_text.hpp
// DescribeNoOriginalBodyDraft, DescribeNoOriginalStepsDraft). The first row is of the kind "result", the row of the second body takes the kind
// of the side where that body sits now, the steps take "reason". Nothing is said of a body whose original was saved. False, and nothing
// added, when no body was exposed without an original. The words follow the place each body stands in now, as AddNoPhotographRows does.
inline bool AddNoOriginalUnexplainedRows(WpdAgentV3Result& result, const VerifiedStillPair& pair,
    const std::optional<m2::CompositePlacement>& composite = std::nullopt) {
    std::vector<std::size_t> bodies;
    for (std::size_t i = 0; i < pair.originals.size(); ++i)
        if (pair.shutter_dispatched[i] && !pair.originals[i].published) bodies.push_back(i);
    if (bodies.empty()) return false;
    const auto placement = composite ? composite->placement : m2::RigPlacement{};
    const auto words = rig_layout_text::BodyCameraWords(placement, rig_layout_text::RigWordForm::plain);
    std::string cameras;
    for (std::size_t k = 0; k < bodies.size(); ++k) {
        const auto i = bodies[k];
        AddRow(result, k == 0 ? std::string_view("result") : rig_layout_text::RefusalRowKindOf(placement, i),
            text::DescribeNoOriginalBodyDraft(pair.originals[i].out_of_focus_after_shutter, words[i]));
        cameras += (k == 0 ? "" : "と") + words[i];
    }
    AddRow(result, "reason", text::DescribeNoOriginalStepsDraft(cameras, text::kBothAfButtonDraft));
    return true;
}

// #466 (H1): the rows for the bodies whose mark was kept because of what the Agent remembers of them (QuietHoldOutcomes: a silent failure that
// repeated, or a late completion notice after one was let go). A headline, then one row for each such body with what happened to it and the
// steps of the hold (a draft: capture_stage_text.hpp DescribeQuietHoldBodyDraft). Nothing is added, and false returned, when there is none.
// The words follow the place each body stands in now, as AddCheckRefusalRows does.
inline bool AddQuietHoldRows(WpdAgentV3Result& result, const QuietHoldOutcomes& quiet, const std::vector<std::string>& aliases,
    bool shutter_sent, const std::optional<m2::CompositePlacement>& composite = std::nullopt, const VerifiedStillPair* pair = nullptr) {
    if (quiet.empty() || aliases.size() != 2) return false;
    const auto placement = composite ? composite->placement : m2::RigPlacement{};
    const auto words = rig_layout_text::BodyCameraWords(placement, rig_layout_text::RigWordForm::plain);
    AddRow(result, "result", std::string(text::DescribeQuietHoldHeadlineDraft(shutter_sent)));
    for (std::size_t i = 0; i < aliases.size(); ++i) {
        const auto found = quiet.find(aliases[i]);
        if (found != quiet.end()) {
            const auto reason = found->second == QuietHoldKept::late_notice ? text::QuietHoldReason::LateNotice
                                                                              : text::QuietHoldReason::RepeatedSilentFailure;
            AddRow(result, rig_layout_text::RefusalRowKindOf(placement, i), text::DescribeQuietHoldBodyDraft(reason, words[i]));
        } else if (pair && pair->shutter_dispatched[i] && !pair->originals[i].published) {
            // The other body of a pair was exposed and the core stated why it made no photograph: that is still said, for that body.
            switch (pair->holds[i].no_photograph) {
            case CaptureNoPhotograph::out_of_focus:
                AddRow(result, rig_layout_text::RefusalRowKindOf(placement, i),
                    text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::OutOfFocus, words[i]));
                break;
            case CaptureNoPhotograph::no_photograph_notice:
                AddRow(result, rig_layout_text::RefusalRowKindOf(placement, i),
                    text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::NoPhotographNotice, words[i]));
                break;
            case CaptureNoPhotograph::none: break;
            }
        }
    }
    return true;
}

// The bodies (in the order of `aliases`) that AddQuietHoldRows gave a row of their own: the ones whose mark was kept for what the Agent
// remembers. AddCheckRefusalRows leaves them out so that no body has two rows, and still says the refusal of the other body.
[[nodiscard]] inline std::array<bool, 2> QuietRowBodies(const QuietHoldOutcomes& quiet, const std::vector<std::string>& aliases) {
    std::array<bool, 2> covered{};
    for (std::size_t i = 0; i < covered.size() && i < aliases.size(); ++i) covered[i] = quiet.contains(aliases[i]);
    return covered;
}

// The placement to name the cameras by in the rows of a one-camera capture, whose setup carries none (the frozen view's placement is kept in
// `request.rig_placement`). Empty when the request has none: the words of today's placement.
[[nodiscard]] inline std::optional<m2::CompositePlacement> OneCameraWordsPlacement(const WpdAgentStillCaptureRequest& request) {
    if (!request.rig_placement) return std::nullopt;
    m2::CompositePlacement composite;
    composite.placement = *request.rig_placement;
    return composite;
}

// Whether every hold that remains is a mark kept for that reason (QuietHoldOutcomes), so that the rows above already say what to do and the
// general notice of a hold (which speaks of notices that could not be read) is left out. A hold of anything else keeps the notice.
[[nodiscard]] inline bool OnlyQuietHoldsRemain(const CameraHolds& current, const QuietHoldOutcomes& quiet) noexcept {
    if (!current.holds_readable || current.holds.empty() || quiet.empty()) return false;
    return std::ranges::all_of(current.holds, [&](const CameraHold& hold) {
        return hold.alias && hold.kind == CameraHoldKind::power_cycle && quiet.contains(*hold.alias);
    });
}

// Whether a capture whose shutter was handed to the transport and made no photograph keeps the one start of Live View for its result, as a
// capture that stopped at its checks does (StoppedAtChecksKeepsLive, #456). Only when every body that was exposed has the capture core's own
// statement that it made no photograph, nothing was published, no hold remains, no stop was requested, every session closed and the
// records were finalized (or the marks of the bodies that were sent nothing were released). It is a change of the rule of #449/#456, which
// kept the start for a capture that sent a shutter only when it completed.
[[nodiscard]] inline bool NoPhotographKeepsLive(const VerifiedStillPair& pair, HeldPairCaptureResult held, bool hold_up,
    const WpdAgentStillCaptureControl& control) {
    if (!(held == HeldPairCaptureResult::completed || held == HeldPairCaptureResult::unsent_marks_released) || hold_up ||
        control.stop_requested.load() || control.ending.load() || control.close_unconfirmed.load() || pair.session_close_unconfirmed ||
        pair.complete || pair.published || pair.holds[0].shutter_uncertain || pair.holds[1].shutter_uncertain)
        return false;
    bool any = false;
    for (std::size_t i = 0; i < pair.holds.size(); ++i) {
        if (!pair.shutter_dispatched[i]) continue;
        if (pair.holds[i].no_photograph == CaptureNoPhotograph::none || pair.originals[i].published) return false;
        any = true;
    }
    return any;
}

// The reason of a hold that remains, in the words of the log: the first of the facts of the capture that holds. `no_original_unexplained`
// (before #466's wording change `records`): the shutter was acknowledged, no original was saved, and not one fact names why a mark remains
// (nothing uncertain, imported, left over or on the card, no mark kept for what the Agent remembers, the notices read to their end). The same
// order as the decision of LogHoldDecision, which says it, and of the rows that name the cases.
inline constexpr std::string_view kHoldReasonNoOriginalUnexplained = "no_original_unexplained";
[[nodiscard]] inline std::string_view HoldKeptReason(const VerifiedStillPair& pair, const QuietHoldOutcomes& quiet) noexcept {
    const auto any = [&](auto member) { return pair.holds[0].*member || pair.holds[1].*member; };
    const auto quiet_is = [&](QuietHoldKept kept) {
        return std::ranges::any_of(quiet, [&](const auto& entry) { return entry.second == kept; });
    };
    const bool unread = !pair.holds[0].notification_read_complete || !pair.holds[1].notification_read_complete;
    return any(&CaptureHoldSignals::shutter_uncertain) ? "shutter_uncertain"
        : any(&CaptureHoldSignals::authorized_import_incomplete) ? "import_incomplete"
        : (any(&CaptureHoldSignals::object_after_failure) || any(&CaptureHoldSignals::additional_unattributed_object)) ? "object_after_failure"
        : any(&CaptureHoldSignals::object_at_preflight) ? "object_at_preflight"
        : any(&CaptureHoldSignals::card_image) ? "card_image"
        : quiet_is(QuietHoldKept::late_notice) ? "late_notice_after_silent_failure"
        : quiet_is(QuietHoldKept::repeated_silent_failure) ? "repeated_silent_failure"
        : unread ? "notification_unread"
        : kHoldReasonNoOriginalUnexplained;
}

// The words of the capture log for the end of the holds of a capture (#466): fixed words only, no identifier, path or measured value.
// `released`: every mark of the capture is gone and the reason is one of nothing_sent, out_of_focus, no_photograph_notice; `kept`: a mark
// remains and the reason is the first of the facts below that holds (`late_notice_after_silent_failure` and `repeated_silent_failure` when the
// Agent's memory of a body kept the mark: `quiet`). When the reason is `notification_unread` and the preflight ledger refused a code that is
// not on the closed list of codes known to say no photograph, `notice_code` is that code ("0x" and four hexadecimal digits). A capture that
// completed and cleared its marks as always says nothing. `core_threw` (L1): the core did not return, so the facts are not the capture's.
inline void LogHoldDecision(const WpdAgentStillCaptureBoundaries& io, const VerifiedStillPair& pair, bool hold_up,
    const QuietHoldOutcomes& quiet = {}, bool core_threw = false) noexcept {
    try {
        const bool shutter_sent = pair.shutter_dispatched[0] || pair.shutter_dispatched[1];
        if (hold_up) {
            if (core_threw) {
                LogWpdCapture(io.log, {{"stage", "hold"}, {"outcome", "kept"}, {"reason", "core_exception"}});
                return;
            }
            const std::string_view reason = HoldKeptReason(pair, quiet);
            const std::uint16_t code = pair.holds[0].unclassified_notice_code ? pair.holds[0].unclassified_notice_code
                                                                              : pair.holds[1].unclassified_notice_code;
            if (reason == "notification_unread" && code != 0) {
                const std::string code_text = WpdStillEventCodeText(code);
                LogWpdCapture(io.log, {{"stage", "hold"}, {"outcome", "kept"}, {"reason", reason}, {"notice_code", code_text}});
            } else {
                LogWpdCapture(io.log, {{"stage", "hold"}, {"outcome", "kept"}, {"reason", reason}});
            }
            return;
        }
        if (pair.complete) return;
        if (!shutter_sent) {
            LogWpdCapture(io.log, {{"stage", "hold"}, {"outcome", "released"}, {"reason", "nothing_sent"}});
            return;
        }
        const bool focus = pair.holds[0].no_photograph == CaptureNoPhotograph::out_of_focus ||
            pair.holds[1].no_photograph == CaptureNoPhotograph::out_of_focus;
        const bool notice = pair.holds[0].no_photograph == CaptureNoPhotograph::no_photograph_notice ||
            pair.holds[1].no_photograph == CaptureNoPhotograph::no_photograph_notice;
        if (focus || notice)
            LogWpdCapture(io.log, {{"stage", "hold"}, {"outcome", "released"}, {"reason", focus ? "out_of_focus" : "no_photograph_notice"}});
    } catch (...) {}
}

// The word of the log for a copy of a transfer that was looked at (#469). Empty: there was no copy, and nothing is said.
[[nodiscard]] inline std::string_view TransportKeptWord(records::TransportRetire outcome) noexcept {
    switch (outcome) {
    case records::TransportRetire::Removed: return {};
    case records::TransportRetire::KeptNoTransferFile: return {};
    case records::TransportRetire::KeptOriginalMissing: return "original_missing";
    case records::TransportRetire::KeptOriginalDiffers: return "original_differs";
    case records::TransportRetire::KeptTransferDiffers: return "transfer_differs";
    case records::TransportRetire::KeptRemoveFailed: return "remove_failed";
    }
    return "remove_failed";
}

// A kept photograph is on the disk once (#469): the copy that the transfer of a body wrote goes when the original of that body was published
// and verified by this capture. The same for a pair, a shot of a calibration and one camera, and for each body by itself (the photograph of
// one body goes on being tidied when the other body made none).
// Called after the camera transaction is over and after the end of the shot was decided (camera side, deadline), so that neither what
// comes of the copy nor the time it takes can change that end. Nothing here is told to the result, to a hold or to the restart of Live View:
// one line of the log says what came of it. Past the deadline of the capture, or once a stop was asked for, the copy stays.
// Not looked at: a body with no published original (its copy is the evidence of what arrived).
inline void RetireTransportCopies(const WpdAgentStillCaptureRequest& request, const records::RecordRun& run, const VerifiedStillPair& pair,
    const WpdAgentStillCaptureBoundaries& io, const WpdAgentStillCaptureControl& control) noexcept {
    for (std::size_t i = 0; i < request.aliases.size(); ++i) {
        const auto& original = pair.originals[i];
        if (!original.published) continue;
        try {
            const auto alias = records::SafeName::Check(request.aliases[i]);
            if (!alias) continue;
            std::string_view kept;
            auto outcome = records::TransportRetire::KeptNoTransferFile;
            if (control.stop_requested.load() || control.ending.load()) kept = "ending";
            else if (WpdAgentStillClock::now() >= request.deadline) kept = "deadline";
            else {
                outcome = records::RetireTransportAfterVerifiedOriginal(run, *alias, original.bytes, original.sha256);
                kept = TransportKeptWord(outcome);
            }
            if (outcome == records::TransportRetire::Removed)
                LogWpdCapture(io.log, {{"stage", "transfer"}, {"camera", request.aliases[i]}, {"outcome", "removed"}});
            else if (!kept.empty())
                LogWpdCapture(io.log, {{"stage", "transfer"}, {"camera", request.aliases[i]}, {"outcome", "kept"}, {"reason", kept}});
        } catch (...) {}
    }
}

} // namespace wpd_agent_still_capture_detail

inline WpdAgentStillCaptureCompletion RunWpdAgentStillCapture(
    const WpdAgentStillCaptureRequest& request, const WpdAgentStillCaptureBoundaries& io,
    const record_store::TrustedRecordRoot& root, CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
    using namespace wpd_agent_still_capture_detail;
    // #426: said at the end of the camera transaction below, and at the latest when this function is left.
    TransactionEnd transaction_end{io, control};
    WpdAgentStillCaptureCompletion completion;
    completion.result = EmptyResult(request.id, ResultReason::StoppedBeforeCapture);
    if (IsOneCameraCapture(request.purpose) || request.one_camera_target != -1 ||
        request.aliases != std::array<std::string, 2>{"CAM-A", "CAM-B"} || control.stop_requested.load() ||
        control.ending.load() || WpdAgentStillClock::now() >= request.deadline) {
        LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "skipped"}, {"reason", "initial_admission"}});
        return completion;
    }
    LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "started"}});
    for (auto& sent : control.command_sent) sent.store(false);
    for (auto& seen : control.live_seen) seen.store(kWpdAgentLiveSeenNotRead);
    for (auto& fault : control.live_fault) fault.store(false);
    auto failure = ResultReason::StoppedBeforeCapture;
    // Whether the approval record matched the settings that the preflight read (#458). Read by the transaction only, never written.
    bool approval_matched = false;
    try {
        CaptureApartment apartment;
        const auto run = records::RecordRun::CreateExclusive(root, request.id);
        // The run folder is copied into the completion for every purpose.
        completion.run = run;
        const auto location = records::HoldsLocation::From(root);
        const std::vector<std::string> aliases(request.aliases.begin(), request.aliases.end());
        VerifiedStillPair pair;
        auto held = HeldPairCaptureResult::hold_finalization_failed;
        // #466: kept outside the core, so that a capture whose core threw can still tell which bodies were sent nothing.
        const NothingSentProbe nothing_sent = [&control, &aliases](std::string_view alias) { return NothingSentTo(control, aliases, alias); };
        bool core_threw = false;
        // #466 (H1): the bodies whose mark was kept because of what the Agent remembers of them (a silent failure that repeated, a late
        // completion notice after one was let go).
        QuietHoldOutcomes quiet_kept;
        try {
            held = RunHeldPairCapture(holds, location, aliases, request.registration_digest, [&] {
                pair = CapturePair(request, run, root, io, control, completion.settings, failure, approval_matched);
                if (pair.holds[0].alias.empty()) {
                    // No camera commands were sent before the preflight admission changed.
                    for (std::size_t i = 0; i < aliases.size(); ++i) {
                        pair.holds[i].alias = aliases[i];
                        pair.holds[i].shutter_not_sent = true;
                        pair.holds[i].notification_read_complete = true;
                    }
                }
                return std::vector<CaptureHoldSignals>(pair.holds.begin(), pair.holds.end());
            }, {}, std::nullopt, nothing_sent, &quiet_kept);
        } catch (...) {
            core_threw = true;
            LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "failed"}, {"reason", "held_capture_exception"}});
        }
        // #426: the camera transaction is over and its hold marks are settled: what the capture borrowed goes back now, before the
        // pictures are joined.
        transaction_end.Now();
        bool hold_up = true;
        bool only_quiet_holds = false;
        bool quiet_rows_added = false;
        bool no_original_rows_added = false;
        try {
            const auto current = ReadCameraHolds(holds, location, aliases, request.registration_digest);
            // #466: a core that threw released the marks of the bodies that were sent nothing before the exception left; what the records
            // hold now decides, not the exception.
            if (core_threw && current.holds_readable && current.holds.empty()) held = HeldPairCaptureResult::unsent_marks_released;
            hold_up = !current.holds_readable || !current.holds.empty() ||
                held == HeldPairCaptureResult::hold_finalization_failed;
            only_quiet_holds = !core_threw && held == HeldPairCaptureResult::completed && OnlyQuietHoldsRemain(current, quiet_kept);
        } catch (...) {}
        LogHoldDecision(io, pair, hold_up, quiet_kept, core_threw);
        // A core that threw after a command that can change what a body reports was handed to its transport cannot say that no shutter was
        // sent (the pair it would have reported is lost): the result says the shot could not be confirmed, as for an unknown shutter.
        if (core_threw && !(NothingSentTo(control, aliases, aliases[0]) && NothingSentTo(control, aliases, aliases[1])))
            failure = ResultReason::CaptureUncertain;
        auto& result = completion.result;
        result.rows.clear();
        const bool shutter_sent = pair.shutter_dispatched[0] || pair.shutter_dispatched[1];
        // A shutter was handed to the transport while the approval record did not match: the session adds the warning row (#458).
        completion.shot_without_approval = shutter_sent && !approval_matched;
        if (shutter_sent && WpdAgentStillClock::now() >= request.deadline) {
            result.camera_side = CameraSide::Deadline;
            result.record.past_deadline = true;
        } else if (pair.holds[0].shutter_uncertain || pair.holds[1].shutter_uncertain) {
            result.camera_side = CameraSide::Uncertain;
            failure = ResultReason::CaptureUncertain;
        } else if (pair.complete) {
            result.camera_side = CameraSide::Complete;
        } else if (shutter_sent) {
            result.camera_side = CameraSide::Failed;
            failure = ResultReason::NoPhotograph;
        }
        for (std::size_t i = 0; i < aliases.size(); ++i) {
            const auto& original = pair.originals[i];
            if (original.published && original.bytes <= kWpdAgentV3MaxCounter)
                result.images.push_back({WpdAgentV3ImageRole::Original, aliases[i], original.sha256,
                    static_cast<std::uint32_t>(original.bytes)});
        }
        if (!result.images.empty()) result.kind = WpdAgentV3ResultKind::OriginalsOnly;
        // #469: the end of the shot is decided above. The copies go before the composite is made, which reads the originals only.
        RetireTransportCopies(request, run, pair, io, control);
        if (ShouldMeasureTilt(request.purpose) && pair.complete && pair.published) {
            // For the tilt against the mat, which is shown and never decides: a failure here changes nothing of the capture.
            try {
                completion.mat_tilt_sources = MatTiltSourcesOf(AliasOrderSelectionOf(request.setup.selection, request.setup.composite_placement),
                    {pair.originals[0].path, pair.originals[1].path}, a0::m2::experimental::grid_sheet_tilt_display::MatTiltClock::now());
                for (std::size_t i = 0; i < completion.mat_tilt_sources.size(); ++i) {
                    completion.mat_tilt_sources[i].sha256 = pair.originals[i].sha256;
                    completion.mat_tilt_sources[i].bytes = pair.originals[i].bytes;
                }
            } catch (...) {
                completion.mat_tilt_sources.clear();
            }
        }
        if (pair.published && ShouldComposeAtCapture(request.purpose)) {
            control.stage.store(WpdAgentV3CaptureStatus::Composing);
            Compose(request, run, pair, result, completion.seam_view, io, &completion.remake);
        } else {
            if (held == HeldPairCaptureResult::record_unwritable) {
                failure = ResultReason::SaveUnavailable;
                LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "refused"}, {"reason", "hold_record_unwritable"}});
            }
            const auto reason = result.record.past_deadline ? ResultReason::Deadline : failure;
            LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "incomplete"}, {"reason", CaptureFailureCode(reason)}});
            // #466: a capture whose bodies each stated why they made no photograph says it for each body, with what to do; otherwise the
            // sentence of an unknown cause. A body whose mark the Agent kept because of what it remembers of it (H1) says that and the steps
            // of the hold instead, for that body.
            quiet_rows_added = (reason == ResultReason::NoPhotograph || reason == ResultReason::StoppedBeforeCapture) && !core_threw &&
                AddQuietHoldRows(result, quiet_kept, aliases, shutter_sent, request.setup.composite_placement, &pair);
            if (!quiet_rows_added) {
                // #466: a hold remains and no fact names why (the shutter was acknowledged, no original was saved): what reached the Agent, and
                // the steps of the hold, in place of the sentence of an unknown cause and of the notice about unread notices.
                no_original_rows_added = reason == ResultReason::NoPhotograph && hold_up && !core_threw &&
                    HoldKeptReason(pair, quiet_kept) == kHoldReasonNoOriginalUnexplained &&
                    AddNoOriginalUnexplainedRows(result, pair, request.setup.composite_placement);
                if (!no_original_rows_added &&
                    !(reason == ResultReason::NoPhotograph && !hold_up && AddNoPhotographRows(result, pair, request.setup.composite_placement)))
                    AppendRows(result, reason);
            }
            // A body that refused its check and has no row of its own above keeps its refusal and what to do about it, also next to the
            // rows of the other body's kept mark (#466).
            AddCheckRefusalRows(result, pair, reason, request.setup.composite_placement,
                quiet_rows_added ? QuietRowBodies(quiet_kept, aliases) : std::array<bool, 2>{});
        }
        // The shots of a calibration end in the flow of the calibration, which shows its own rows: only a pair capture says this here.
        if (request.purpose == WpdAgentCapturePurpose::pair) AddOriginalsAsShotRow(result, request.setup.composite_placement);
        // The general notice of a hold speaks of notices that could not be read; when every remaining mark is one that the rows above
        // already explained (and gave the steps for), it is left out.
        // #466: the rows of a hold with no named fact already say what to do; the notice that speaks of unread notices would be untrue there.
        if (hold_up && !(quiet_rows_added && only_quiet_holds) && !no_original_rows_added) AppendHoldNotice(result);
        completion.may_restart = (result.camera_side == CameraSide::Complete && !hold_up && !control.stop_requested.load() &&
            !control.ending.load()) ||
            // A core that threw may have left a session open (the transaction did not finish), so nothing is kept for it (#466).
            (!core_threw && result.camera_side == CameraSide::NotSent && StoppedAtChecksKeepsLive(pair, held, hold_up, control)) ||
            (!core_threw && result.camera_side == CameraSide::Failed && NoPhotographKeepsLive(pair, held, hold_up, control));
        // A calibration shot is not composed, photo-corrected or measured for the level here; the flow of the calibration takes its end.
        if (IsCalibrationCapture(request.purpose)) EndCalibrationShot(request, run, pair, hold_up, control, completion);
    } catch (...) {
        LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "failed"}, {"reason", "session_or_storage"}});
        if (completion.result.rows.empty()) AppendRows(completion.result, ResultReason::SaveUnavailable);
    }
    return completion;
}

// A one-camera capture (#351): the shot and the saving of one body, `request.one_camera_target` (0 is CAM-A, 1 is CAM-B). It runs the same
// transaction as a pair capture, with the same preflight of both bodies, and exposes the target only; the other body gets the read-only
// preflight and nothing else. It applies no left/right pair rule, reads no approval record and keeps no settings (`completion.settings` stays
// empty and `shot_without_approval` false: #458). A state of the other body alone (StillOneCameraOtherMayStay) does not stop it; its notices,
// its Close, the registration and every refusal of the target still do. Nothing is composed, photo-corrected, measured for the level or
// handed to the live view, and no run of it is a calibration shot: the one original is saved and that is all.
//   - The mark of the run (state/one-camera.json) is written before the first command. When it cannot be written no command is sent.
//   - Both aliases are held as for a pair (RunHeldPairCapture): the other body's hold is cleared when its preflight closed and its
//     notifications were read; the target's is cleared after its original was imported, verified and its notifications were read.
//     A body that is not present (`request.present`, #460: not found when Live View started) is the exception: it is not opened, nothing is
//     sent to it and no mark is written for it, so there is none to clear and a record that is already there is not touched. What is read
//     is still every registered body: a hold on the absent one stops the capture as it does for a pair. A target that is not present ends
//     the function before the run folder is made and before any command.
//   - `completion.one_camera` is always set: the target and how the capture ended (saved, not captured, or uncertain). A saved capture
//     has one Original image, the kind OriginalsOnly and the one choice Retake; the sentences of a one-camera result are not made here.
//   - No shutter is sent twice, none to the other body, and no image of another run or another body is taken in place of the target's.
inline WpdAgentStillCaptureCompletion RunWpdAgentStillCaptureOne(
    const WpdAgentStillCaptureRequest& request, const WpdAgentStillCaptureBoundaries& io,
    const record_store::TrustedRecordRoot& root, CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
    using namespace wpd_agent_still_capture_detail;
    // #426: said at the end of the camera transaction below, and at the latest when this function is left.
    TransactionEnd transaction_end{io, control};
    const int target = request.one_camera_target;
    const bool valid_target = target == 0 || target == 1;
    WpdAgentStillCaptureCompletion completion;
    completion.result = EmptyResult(request.id, ResultReason::StoppedBeforeCapture);
    completion.one_camera = WpdAgentOneCameraShot{valid_target ? target : -1, WpdAgentOneCameraEnd::not_captured};
    if (!IsOneCameraCapture(request.purpose) || !valid_target ||
        request.aliases != std::array<std::string, 2>{"CAM-A", "CAM-B"} || control.stop_requested.load() ||
        control.ending.load() || WpdAgentStillClock::now() >= request.deadline) {
        LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "skipped"}, {"reason", "initial_admission"}});
        return completion;
    }
    if (!request.present[static_cast<std::size_t>(target)]) {
        LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "skipped"}, {"reason", "one_camera_target_absent"}});
        return completion;
    }
    LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "started"}});
    LogWpdCapture(io.log, {{"stage", "one_camera"}, {"outcome", "target"}, {"camera", CaptureCameraAlias(target)}});
    const bool other_present = request.present[target == 0 ? 1U : 0U];
    if (!other_present)
        LogWpdCapture(io.log, {{"stage", "one_camera"}, {"outcome", "other_absent"}, {"camera", CaptureCameraAlias(target == 0 ? 1 : 0)}});
    for (auto& sent : control.command_sent) sent.store(false);
    for (auto& seen : control.live_seen) seen.store(kWpdAgentLiveSeenNotRead);
    for (auto& fault : control.live_fault) fault.store(false);
    auto failure = ResultReason::StoppedBeforeCapture;
    try {
        CaptureApartment apartment;
        const auto run = records::RecordRun::CreateExclusive(root, request.id);
        completion.run = run;
        if (!WriteOneCameraRecord(run, target)) {
            LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "refused"}, {"reason", "one_camera_record_unwritable"}});
            completion.result.rows.clear();
            AppendRows(completion.result, ResultReason::SaveUnavailable);
            return completion;
        }
        const auto location = records::HoldsLocation::From(root);
        const std::vector<std::string> aliases(request.aliases.begin(), request.aliases.end());
        // The bodies that get a mark: the present ones only (#460). The facts the core returns are the same bodies' facts, in the same order.
        std::vector<std::string> marked;
        for (std::size_t i = 0; i < aliases.size(); ++i)
            if (request.present[i]) marked.push_back(aliases[i]);
        VerifiedStillPair pair;
        auto held = HeldPairCaptureResult::hold_finalization_failed;
        // #466: kept outside the core, so that a capture whose core threw can still tell which bodies were sent nothing.
        const NothingSentProbe nothing_sent = [&control, &aliases](std::string_view alias) { return NothingSentTo(control, aliases, alias); };
        bool core_threw = false;
        // #466 (H1): see the pair function.
        QuietHoldOutcomes quiet_kept;
        try {
            held = RunHeldPairCapture(holds, location, aliases, request.registration_digest, [&] {
                pair = CaptureOne(request, run, root, io, control, failure);
                if (pair.holds[0].alias.empty()) {
                    // No camera commands were sent before the preflight admission changed.
                    for (std::size_t i = 0; i < aliases.size(); ++i) {
                        pair.holds[i].alias = aliases[i];
                        pair.holds[i].shutter_not_sent = true;
                        pair.holds[i].notification_read_complete = true;
                    }
                }
                std::vector<CaptureHoldSignals> facts;
                for (std::size_t i = 0; i < aliases.size(); ++i)
                    if (request.present[i]) facts.push_back(pair.holds[i]);
                return facts;
            }, {}, marked, nothing_sent, &quiet_kept);
        } catch (...) {
            core_threw = true;
            LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "failed"}, {"reason", "held_capture_exception"}});
        }
        // #426: the camera transaction is over and its hold marks are settled: what the capture borrowed goes back now.
        transaction_end.Now();
        const auto& original = pair.originals[target];
        const bool shutter_sent = pair.shutter_dispatched[target];
        const bool uncertain = pair.holds[target].shutter_uncertain;
        // The one reading of "the target was captured" is StillOneShutterTargetCaptured (not `error`, `complete` or `published` alone); the
        // image column is what was published of the target, as for a pair.
        const bool in_folder = original.published && original.bytes >= 1 && original.bytes <= kWpdAgentV3MaxCounter;
        const bool saved = !uncertain && in_folder && StillOneShutterTargetCaptured(pair, target);
        const bool past_deadline = shutter_sent && WpdAgentStillClock::now() >= request.deadline;
        // The shutter was sent and the original is in the folder, but the capture does not count it as saved (a stop request or a session
        // close that failed after the original was published): whether the shot ended cannot be told, so it is not said that no photograph
        // was made. A deadline keeps its own reading below.
        const bool unconfirmed_in_folder = shutter_sent && !uncertain && !saved && in_folder && !past_deadline;
        const bool unconfirmed = uncertain || unconfirmed_in_folder;
        completion.one_camera->end = unconfirmed ? WpdAgentOneCameraEnd::uncertain
            : saved ? WpdAgentOneCameraEnd::saved : WpdAgentOneCameraEnd::not_captured;
        bool hold_up = true;
        bool only_quiet_holds = false;
        bool quiet_rows_added = false;
        try {
            const auto current = ReadCameraHolds(holds, location, aliases, request.registration_digest);
            // #466: see the pair function. What the records hold after a core that threw decides, not the exception.
            if (core_threw && current.holds_readable && current.holds.empty()) held = HeldPairCaptureResult::unsent_marks_released;
            hold_up = !current.holds_readable || !current.holds.empty() ||
                held == HeldPairCaptureResult::hold_finalization_failed;
            // When a shutter was sent, the session makes the sentence of the target from `one_camera` alone, so the notice stays unless the
            // target is the one body whose mark was kept for this reason.
            only_quiet_holds = !core_threw && held == HeldPairCaptureResult::completed && OnlyQuietHoldsRemain(current, quiet_kept) &&
                (!pair.shutter_dispatched[target] || (quiet_kept.size() == 1 && quiet_kept.contains(aliases[target])));
        } catch (...) {}
        LogHoldDecision(io, pair, hold_up, quiet_kept, core_threw);
        // A core that threw after a command that can change what a body reports was handed to its transport cannot say that no shutter was
        // sent: the result says the shot could not be confirmed (#466).
        if (core_threw && !(NothingSentTo(control, aliases, aliases[0]) && NothingSentTo(control, aliases, aliases[1])))
            failure = ResultReason::CaptureUncertain;
        auto& result = completion.result;
        result.rows.clear();
        if (past_deadline) {
            result.camera_side = CameraSide::Deadline;
            result.record.past_deadline = true;
        } else if (unconfirmed) {
            result.camera_side = CameraSide::Uncertain;
            failure = ResultReason::CaptureUncertain;
        } else if (saved) {
            result.camera_side = CameraSide::Complete;
        } else if (shutter_sent) {
            result.camera_side = CameraSide::Failed;
            failure = ResultReason::NoPhotograph;
            // #466: the capture core's statement that the shutter made no photograph, kept for the session's result sentence. Only when
            // nothing is left (no hold) and no original is in the folder.
            if (!hold_up && !in_folder) completion.one_camera->no_photograph = pair.holds[target].no_photograph;
            // #466 (H1): the target made a silent failure again, so its mark is kept and its result sentence says so, with the steps.
            if (hold_up && !in_folder && !core_threw) {
                const auto kept = quiet_kept.find(aliases[target]);
                if (kept != quiet_kept.end()) completion.one_camera->quiet_hold = kept->second;
                // #466: a hold remains and no fact names why: the session says what reached the Agent and the steps of the hold, and leaves
                // out the notice about unread notices (OneCameraResultOf).
                else if (HoldKeptReason(pair, quiet_kept) == kHoldReasonNoOriginalUnexplained)
                    completion.one_camera->no_original = original.out_of_focus_after_shutter ? WpdAgentNoOriginal::focus_answered
                                                                                              : WpdAgentNoOriginal::silent;
            }
        }
        if (in_folder && !unconfirmed) {
            result.images.push_back({WpdAgentV3ImageRole::Original, aliases[target], original.sha256,
                static_cast<std::uint32_t>(original.bytes)});
            result.kind = WpdAgentV3ResultKind::OriginalsOnly;
        }
        // #469: as for a pair, after the end of the shot was decided.
        RetireTransportCopies(request, run, pair, io, control);
        if (saved) {
            if (result.record.past_deadline) AppendRows(result, ResultReason::Deadline);
        } else {
            if (held == HeldPairCaptureResult::record_unwritable) {
                failure = ResultReason::SaveUnavailable;
                LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "refused"}, {"reason", "hold_record_unwritable"}});
            }
            const auto reason = result.record.past_deadline ? ResultReason::Deadline : failure;
            LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "incomplete"}, {"reason", CaptureFailureCode(reason)}});
            // #466 (H1): a body whose mark the Agent kept because of what it remembers of it says that and the steps of the hold.
            // The words follow the placement of the frozen view (its setup carries none for one body), so that "left" and "right" name the
            // body on that side now and not the body that is there in today's placement.
            const auto words_placement = OneCameraWordsPlacement(request);
            quiet_rows_added = (reason == ResultReason::NoPhotograph || reason == ResultReason::StoppedBeforeCapture) && !core_threw &&
                AddQuietHoldRows(result, quiet_kept, aliases, pair.shutter_dispatched[target], words_placement);
            if (!quiet_rows_added) AppendRows(result, reason);
            AddCheckRefusalRows(result, pair, reason, words_placement,
                quiet_rows_added ? QuietRowBodies(quiet_kept, aliases) : std::array<bool, 2>{});
        }
        if (hold_up && !(quiet_rows_added && only_quiet_holds)) AppendHoldNotice(result);
        completion.may_restart = (result.camera_side == CameraSide::Complete && !hold_up && !control.stop_requested.load() &&
            !control.ending.load()) ||
            // A core that threw may have left a session open (the transaction did not finish), so nothing is kept for it (#466).
            (!core_threw && result.camera_side == CameraSide::NotSent && StoppedAtChecksKeepsLive(pair, held, hold_up, control)) ||
            (!core_threw && result.camera_side == CameraSide::Failed && NoPhotographKeepsLive(pair, held, hold_up, control));
    } catch (...) {
        LogWpdCapture(io.log, {{"stage", "worker"}, {"outcome", "failed"}, {"reason", "session_or_storage"}});
        if (completion.result.rows.empty()) AppendRows(completion.result, ResultReason::SaveUnavailable);
    }
    return completion;
}

// The setup of the composite of a calibration's drawing pair. `used_condition`: the condition v3 that the desk read when the composing began,
// whichever way the person decided (use, quit, a confirmation that wrote nothing, a drawing shot that a deadline stopped); the composite is
// made with that condition, the way the development window makes it (it reads the settings folder when the composing starts). Its position is
// DecidedPairPosition's: the position of the shot while the condition in force is the one the shot was taken under, and the new condition's own
// position when the condition was replaced meanwhile (a calibration that was used, or a revision that another tool wrote: the hand position is
// dropped with the condition it belonged to). When nothing could be read, the frozen view of the shot as it is (the condition and P of that
// moment).
[[nodiscard]] inline WpdAgentStillCaptureSetup DecidedComposeSetup(const WpdAgentStillCaptureSetup& at_shot,
    const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used_condition) {
    if (!used_condition) return at_shot;
    // The condition that the shot was taken under: the one that its setup holds.
    const auto* shot_condition = at_shot.selection.loaded
        ? std::get_if<a0::m2::experimental::LoadedFixedCompositeConditionV3>(&*at_shot.selection.loaded) : nullptr;
    const std::string_view shot_condition_sha256 = shot_condition ? std::string_view(shot_condition->file_sha256) : std::string_view{};
    // A shot taken under a provisional condition whose calibration was not used (quit, nothing written): the composite is made with what the
    // shot was taken with. The same when the condition in force is for another placement than the one the shot was taken with.
    if (DecidedComposeKeepsShotCondition(at_shot, used_condition)) return at_shot;
    auto setup = at_shot;
    if (at_shot.composite_placement) {
        const auto& shot_placement = *at_shot.composite_placement;
        setup.composite_placement = a0::m2::experimental::CompositePlacement{shot_placement.placement, false, std::nullopt,
            shot_placement.layout_record_unreadable};
    }
    setup.selection.loaded = *used_condition;
    setup.position = DecidedPairPosition(shot_condition_sha256, at_shot.position, &*used_condition);
    return setup;
}

// The composite of a calibration's drawing pair, after the decision or after a shot that only a deadline or a hold stopped: the same
// wpd_agent_still_capture_detail::Compose as a pair capture (so the same photo correction and the same result rows), on the two verified
// originals of `shot`, into the review folder of its run. No camera. `io.verified_review` gets the record (the desk hands it to the live view
// on the host thread). The result's run id is the shot's. `seam_view`: the answer to seamView of the composite, made by the same Compose as
// for a pair capture; empty when no composite was saved. `remake` (#471): when given, set to what the hand adjustment of the result needs
// of the saved composite, made by Compose as for a pair capture (the same basis: the same remake, preview and check of a step).
[[nodiscard]] inline WpdAgentV3Result ComposeCalibrationPair(const WpdAgentCalibrationShot& shot, const WpdAgentStillCaptureSetup& setup,
    WpdAgentStillClock::time_point deadline, const WpdAgentStillCaptureBoundaries& io, std::optional<WpdAgentV3SeamView>& seam_view,
    std::optional<WpdAgentRemakeBasis>* remake = nullptr) {
    using namespace wpd_agent_still_capture_detail;
    seam_view.reset();
    if (remake) remake->reset();
    if (!shot.run || shot.end == WpdAgentCalibrationShotEnd::failed)
        throw std::logic_error("a calibration pair without its verified originals cannot be composed");
    const auto id = records::RunId::Check(shot.run->Path().filename().string());
    if (!id) throw std::logic_error("the run folder of a calibration pair has no run id");
    WpdAgentV3Result result;
    result.run_id = id->Str();
    result.choices = {WpdAgentV3Choice::Retake};
    result.camera_side = shot.past_deadline ? CameraSide::Deadline : CameraSide::Complete;
    result.record.past_deadline = shot.past_deadline;
    VerifiedStillPair pair;
    pair.complete = true;
    pair.published = true;
    for (std::size_t i = 0; i < shot.originals.size(); ++i) {
        const auto& kept = shot.originals[i];
        auto& original = pair.originals[i];
        original.success = true;
        original.published = true;
        original.path = kept.path;
        original.sha256 = kept.sha256;
        original.bytes = kept.bytes;
        if (kept.bytes >= 1 && kept.bytes <= kWpdAgentV3MaxCounter)
            result.images.push_back({WpdAgentV3ImageRole::Original, kept.alias, kept.sha256, static_cast<std::uint32_t>(kept.bytes)});
    }
    if (!result.images.empty()) result.kind = WpdAgentV3ResultKind::OriginalsOnly;
    WpdAgentStillCaptureRequest request{*id, {shot.originals[0].alias, shot.originals[1].alias}, shot.registration_digest, deadline, setup,
        WpdAgentCapturePurpose::calibration_decided};
    try {
        Compose(request, *shot.run, pair, result, seam_view, io, remake);
    } catch (...) {
        seam_view.reset();
        if (remake) remake->reset();
        AppendRows(result, ResultReason::SaveUnavailable);
    }
    AddOriginalsAsShotRow(result, setup.composite_placement);
    if (shot.hold_up) AppendHoldNotice(result);
    capture_stage_text::AdaptRowsToCalibrationShotDraft(result.rows);
    return result;
}

// The compose of the drawing's pair that the Agent's main gives the calibration desk (WpdAgentRecalibrationCompose): the composite of the
// decided calibration, made with the setup of DecidedComposeSetup and with no verified_review (the decided composite is not given to the live
// view, ShouldApplyVerifiedReview). The main and the tests of the desk both give this one function, so that the compose the tests run is the
// compose the Agent runs.
[[nodiscard]] inline WpdAgentV3Result ComposeDecidedCalibrationPair(const WpdAgentCalibrationShot& shot,
    const std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3>& used_condition, WpdAgentStillClock::time_point deadline,
    std::optional<WpdAgentV3SeamView>& seam_view, std::optional<WpdAgentRemakeBasis>& remake) {
    WpdAgentStillCaptureBoundaries io;
    return ComposeCalibrationPair(shot, DecidedComposeSetup(shot.setup, used_condition), deadline, io, seam_view, &remake);
}

} // namespace a0::phase0::experimental
