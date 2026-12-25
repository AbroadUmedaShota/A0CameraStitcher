#include "a0/phase0/experimental/capture_stage_text.hpp"
#include "a0/phase0/experimental/still_preflight_text.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace text = a0::phase0::experimental::capture_stage_text;
namespace fs = std::filesystem;
using a0::common::protocol_json::BasicJsonParser;
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
using a0::phase0::experimental::IsValidWpdAgentText;
using a0::phase0::experimental::IsWpdAgentV3DisplayText;
using a0::phase0::experimental::IsWpdAgentV3Text;
using a0::phase0::experimental::WpdAgentV2PositionWord;
using a0::phase0::experimental::WpdAgentV2PositionWordKind;
using a0::phase0::experimental::IsWpdAgentV2NonEmptyText;
using a0::phase0::experimental::kWpdAgentMaxTextBytes;
using a0::phase0::experimental::WpdAgentV2TextMentionsCameraAlias;

struct FixtureReader {
    [[noreturn]] static void Fail(std::string_view code, std::string_view message) {
        throw std::runtime_error(std::string(code) + ": " + std::string(message));
    }
};

std::size_t checked_texts = 0;

void Require(bool value, std::string_view message) {
    if (!value) throw std::runtime_error(std::string(message));
}

JsonValue ReadFixture(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    Require(static_cast<bool>(input), "fixture could not be opened");
    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    return BasicJsonParser<FixtureReader>(bytes).Parse();
}

const JsonValue& Field(const JsonValue& value, std::string_view name) {
    return value.object.at(std::string(name));
}

std::string_view StringField(const JsonValue& value, std::string_view name) {
    const auto& field = Field(value, name);
    Require(field.kind == JsonKind::string, "fixture expected a string field");
    return field.string;
}

void CheckText(std::string_view actual, std::string_view expected, bool allow_alias = false) {
    if (actual != expected) {
        // Both are sentences of the screen (no path, no identifier), so the message may carry them.
        throw std::runtime_error("display text bytes differ from the expected text: got [" + std::string(actual) + "] expected [" +
            std::string(expected) + "]");
    }
    if (actual.empty()) return;
    ++checked_texts;
    Require(IsValidWpdAgentText(actual), "display text violates the existing text rules");
    if (!allow_alias) {
        Require(IsWpdAgentV2NonEmptyText(actual) && actual.find("CAM-") == std::string_view::npos,
            "display text contains a camera alias");
    }
    static const std::regex run_id("run-[0-9]+-[0-9]+", std::regex_constants::icase);
    Require(!std::regex_search(actual.begin(), actual.end(), run_id), "display text contains a run identifier");
    for (const std::string_view word : {"合格", "通った", "成功", "良い"}) {
        Require(actual.find(word) == std::string_view::npos, "display text contains a prohibited judgement");
    }
}

template <typename Rows>
void CheckRows(const Rows& actual, const std::vector<JsonValue>& expected, bool allow_alias = false) {
    Require(actual.size() == expected.size(), "display row count differs from fixture");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        Require(actual[i].kind == StringField(expected[i], "kind"), "display row kind differs from fixture");
        CheckText(actual[i].text, StringField(expected[i], "text"), allow_alias);
    }
}

void CheckConfirm(const text::Confirmation& actual, const JsonValue& expected, bool allow_alias = false) {
    CheckText(actual.text, StringField(expected, "text"), allow_alias);
    CheckText(actual.accept, StringField(expected, "accept"), allow_alias);
    CheckText(actual.cancel, StringField(expected, "cancel"), allow_alias);
}

// The recovery that the hold record and the session's memory give a hold (camera_hold.hpp ReadSnapshot and Refresh): a registration
// that changed always asks for both the power cycle and the card check; a card check is its own; a mark of unknown records asks for the
// power cycle (the fixtures' unknown records are no camera marks). A power cycle asks for the card check as well only when a card-check
// hold of the same camera is listed beside it (#466): without one it asks for the power cycle alone, so a sample whose power cycle has no
// card-check hold of its camera has the power-cycle-only sentence, and `state-hold-same-camera` (both listed) has the combined one.
text::HoldRecovery RecoveryOf(text::HoldKind kind, bool card_check_of_same_camera) {
    return kind == text::HoldKind::RegistrationChanged || (kind == text::HoldKind::PowerCycle && card_check_of_same_camera)
        ? text::HoldRecovery::PowerCycleAndCardCheck : text::HoldRecovery::Standard;
}

void CheckHolds(const JsonValue& state) {
    for (const auto& hold : Field(state, "holds").array) {
        const auto kind_token = StringField(hold, "kind");
        text::HoldKind kind;
        if (kind_token == "powerCycle") kind = text::HoldKind::PowerCycle;
        else if (kind_token == "cardCheck") kind = text::HoldKind::CardCheck;
        else if (kind_token == "recordsMissing") kind = text::HoldKind::RecordsMissing;
        else if (kind_token == "registrationChanged") kind = text::HoldKind::RegistrationChanged;
        else if (kind_token == "unknownRecord") kind = text::HoldKind::UnknownRecord;
        else throw std::runtime_error("unknown hold kind in fixture");

        std::optional<text::HoldCause> cause;
        const auto& cause_field = Field(hold, "cause");
        if (cause_field.kind != JsonKind::null_value) {
            const auto token = StringField(hold, "cause");
            if (token == "inFlight") cause = text::HoldCause::InFlight;
            else if (token == "importIncomplete") cause = text::HoldCause::ImportIncomplete;
            else if (token == "shutterUncertain") cause = text::HoldCause::ShutterUncertain;
            else if (token == "objectAfterFailure") cause = text::HoldCause::ObjectAfterFailure;
            else if (token == "objectAtPreflight") cause = text::HoldCause::ObjectAtPreflight;
            else if (token == "cardImage") cause = text::HoldCause::CardImage;
            else if (token == "recordUnreadable") cause = text::HoldCause::RecordUnreadable;
            else throw std::runtime_error("unknown hold cause in fixture");
        }
        const auto& alias_field = Field(hold, "alias");
        const std::string_view alias = alias_field.kind == JsonKind::null_value ? "" : StringField(hold, "alias");
        const bool card_check_of_same_camera = !alias.empty() && std::ranges::any_of(Field(state, "holds").array, [&](const JsonValue& other) {
            return StringField(other, "kind") == "cardCheck" && Field(other, "alias").kind != JsonKind::null_value &&
                StringField(other, "alias") == alias;
        });
        const auto actual = text::DescribeHold(kind, cause, alias, RecoveryOf(kind, card_check_of_same_camera));
        Require(actual.has_value(), "hold did not produce text");
        CheckRows(actual->rows, Field(hold, "rows").array, !alias.empty());
        CheckRows(actual->result_rows, Field(hold, "resultRows").array, !alias.empty());
        CheckText(actual->action, StringField(hold, "action"), !alias.empty());
        CheckConfirm(actual->confirm, Field(hold, "confirm"), !alias.empty());
    }
}

void CheckSettings(const JsonValue& state) {
    const auto& settings = Field(state, "settings");
    const auto status = StringField(settings, "status");
    std::optional<text::SettingsText> actual;
    if (status == "unread") actual = text::DescribeSettings(text::SettingsStatus::Unread);
    else if (status == "mismatch") {
        actual = text::DescribeSettings(text::SettingsStatus::Mismatch, std::nullopt, text::SettingDifference::Iso);
    } else {
        Require(status == "notApproved" || status == "approved", "unknown settings status in fixture");
        actual = text::DescribeSettings(status == "approved" ? text::SettingsStatus::Approved :
            text::SettingsStatus::NotApproved, text::SettingsSummary{100, 1, 125, 800});
    }
    Require(actual.has_value(), "settings did not produce text");
    CheckRows(actual->rows, Field(settings, "rows").array);
    CheckText(actual->action, StringField(settings, "action"));
    CheckConfirm(actual->confirm, Field(settings, "confirm"));
}

std::string_view PressRefusalText(std::string_view code) {
    for (const auto& entry : text::kPressRefusals) {
        if (entry.code == code) return entry.text;
    }
    throw std::runtime_error("unknown press refusal code");
}

bool CaptureInProgress(std::string_view status) {
    return status == "stoppingLive" || status == "capturing" || status == "composing";
}

bool AllCameras(const JsonValue& state, std::string_view camera_state) {
    const auto& cameras = Field(state, "cameras").array;
    if (cameras.empty()) return false;
    for (const auto& camera : cameras) {
        if (StringField(camera, "state") != camera_state) return false;
    }
    return true;
}

const JsonValue& PressOf(const JsonValue& state, std::string_view name) {
    for (const auto& press : Field(state, "presses").array) {
        if (StringField(press, "press") == name) return press;
    }
    throw std::runtime_error("press missing from fixture");
}

const JsonValue& CameraOf(const JsonValue& state, std::string_view alias) {
    for (const auto& camera : Field(state, "cameras").array) {
        if (StringField(camera, "alias") == alias) return camera;
    }
    throw std::runtime_error("focus row of a camera that is not listed");
}

// A session that runs on one camera (#460): the registered pair was looked for when Live started and one body was not found. The state says
// so with the row of kind cameraMissing in capture.rows; the camera that was found runs, and the one that was not found is shown stopped.
bool OneCameraState(const JsonValue& state) {
    bool says_missing = false;
    for (const auto& row : Field(Field(state, "capture"), "rows").array) {
        says_missing = says_missing || StringField(row, "kind") == text::kCameraMissingRowKind;
    }
    if (!says_missing) return false;
    std::size_t live = 0;
    std::size_t stopped = 0;
    for (const auto& camera : Field(state, "cameras").array) {
        const auto camera_state = StringField(camera, "state");
        live += camera_state == "live" ? 1U : 0U;
        stopped += camera_state == "stopped" ? 1U : 0U;
    }
    Require(live == 1U && stopped == 1U, "a state of one camera has one camera that runs and one that is not found");
    return true;
}

// The camera that was not found in a session on one camera: it is the one that does not run.
bool CameraNotFound(const JsonValue& state, const JsonValue& camera) {
    return OneCameraState(state) && StringField(camera, "state") != "live";
}

// Whether the cameras that were found run: both in a session of two cameras, the one that was found in a session on one camera.
bool FoundCamerasLive(const JsonValue& state) {
    return OneCameraState(state) ? true : AllCameras(state, "live");
}

// The sentence of a press that needs both cameras while Live does not run on both: in a session on one camera that runs, it says that only
// one camera is there (WpdCameraAgentV3Session::PairOnlyReason); otherwise it is the sentence of liveNotRunning. Empty when both run.
std::string_view PairNeedsLiveRefusal(const JsonValue& state) {
    if (AllCameras(state, "live")) return {};
    return OneCameraState(state) ? text::kOneCameraPressReasonText : PressRefusalText("liveNotRunning");
}

// The reason the stage 3 session writes for a refused CapturePair (WpdCameraAgentV3Session::State): the sentence of its code, except
// that a capture refused for a stopped live says how to start one, and a capture kept away by a focus press says that press's sentence.
std::string_view CaptureRefusalReason(const JsonValue& state) {
    const auto& allowed = Field(Field(state, "capture"), "allowed");
    if (Field(allowed, "allowed").boolean) return {};
    const auto code = StringField(allowed, "code");
    if (code == "liveNotRunning") return text::DescribeStateReason(text::StateReason::LiveRequiredForCapture);
    if (code == "compositeNotReady") {
        for (const auto& row : Field(state, "focus").array) {
            if (StringField(row, "status") == "running") return StringField(row, "text");
        }
        // A session on one camera cannot make the composite of the pair: the reason says that only one camera is there.
        if (OneCameraState(state)) return text::kOneCameraPressReasonText;
    }
    return PressRefusalText(code);
}

// What the stage 3 session writes in a row of the press table, from the fixture's state, in the order the session decides it
// (WpdCameraAgentV3Session::State): empty when the press is allowed. Nothing for StartLive, StopLive and StepPosition outside a
// capture: the stage 2 session writes those rows (wpd_camera_agent_session.hpp and wpd_camera_agent_v2_session.hpp), and this test
// does not read its headers. A recording destination preparation and an unconfirmed capture close are not in any state fixture.
std::optional<std::string_view> ExpectedPressReason(const JsonValue& state, std::string_view name) {
    const auto status = StringField(Field(state, "capture"), "status");
    if (name == "CapturePair") return CaptureRefusalReason(state);
    if (CaptureInProgress(status)) {
        if (name != "StopLive") return PressRefusalText("captureRunning");
        // CanStopCapture: a stop is taken until composing begins (no fixture has asked for a stop yet).
        return status == "composing" ? PressRefusalText("liveNotRunning") : std::string_view{};
    }
    if (name == "StartLive" || name == "StopLive" || name == "StepPosition") return std::nullopt;
    if (name == "ReturnToAutomatic") {
        // ReturnRefusal, with the product's boundary for the return installed.
        if (const auto refusal = PairNeedsLiveRefusal(state); !refusal.empty()) return refusal;
        if (StringField(Field(state, "placement"), "source") != "manual") return PressRefusalText("noManualPosition");
        return std::string_view{};
    }
    if (name == "ReleaseCameraHold") {
        // ReleaseAvailability: both sessions closed (every camera stopped and StartLive allowed), the holds readable, a hold up.
        const bool closed = AllCameras(state, "stopped") && Field(PressOf(state, "StartLive"), "allowed").boolean;
        if (!closed) return PressRefusalText("liveRunning");
        if (!Field(state, "holdsReadable").boolean) return PressRefusalText("holdRecordUnreadable");
        if (Field(state, "holds").array.empty()) return PressRefusalText("holdNotFound");
        return std::string_view{};
    }
    if (name == "ApproveCaptureSettings") {
        // ApprovalAvailability.
        const auto settings = StringField(Field(state, "settings"), "status");
        if (settings == "mismatch") return PressRefusalText("settingsMismatch");
        if (settings != "notApproved") return PressRefusalText("noSettingsToApprove");
        return std::string_view{};
    }
    if (name == "AutoFocus" || name == "FocusNear" || name == "FocusFar") {
        // Allowed when a camera's focus row offers the action, else focusUnavailable.
        const char* key = name == "AutoFocus" ? "autoFocus" : name == "FocusNear" ? "near" : "far";
        for (const auto& row : Field(state, "focus").array) {
            if (Field(Field(row, key), "allowed").boolean) return std::string_view{};
        }
        return PressRefusalText("focusUnavailable");
    }
    if (name == "AutoAdjust") {
        // The estimate button, in the session's order after a capture: a stopped live, then no estimate to ask for. In the fixtures
        // every read condition has a live estimate and the Agent has the estimate, so no estimate is "no condition read" (placement
        // none). An estimate that runs, a position from the photos that waits to be drawn and a hand that moves do not refuse the
        // row: the press is taken and the composite rows say it, as in the development preview.
        if (const auto refusal = PairNeedsLiveRefusal(state); !refusal.empty()) return refusal;
        if (StringField(Field(state, "placement"), "source") == "none") return PressRefusalText("autoAdjustUnavailable");
        return std::string_view{};
    }
    throw std::runtime_error("unknown press in fixture");
}

std::size_t stage2_presses = 0;

void CheckPresses(const JsonValue& state) {
    for (const auto& press : Field(state, "presses").array) {
        const auto expected = ExpectedPressReason(state, StringField(press, "press"));
        if (!expected) {
            ++stage2_presses;
            continue;
        }
        Require(Field(press, "allowed").boolean == expected->empty(), "press allowance differs from the session's");
        CheckText(*expected, StringField(press, "reason"));
    }
}

// The fixtures of a live pair whose focus rows the state does not decide: in the Agent built without the focus entrance (the default)
// the session says that this build has no focus, and in the Agent built with it the entrance gives each camera's reason from its focus
// mode, its turn and the lease. Their rows keep the sentence of focusUnavailable and are not compared (README of the fixtures).
constexpr std::array<std::string_view, 12> kUndecidedLiveFocusRows{
    "state-capture-composite.response.json", "state-capture-composite-revision.response.json",
    "state-capture-composite-unmeasured.response.json",
    "state-capture-composite-warning.response.json", "state-capture-corrected.response.json",
    "state-capture-kept-by-hand.response.json", "state-capture-no-condition.response.json",
    "state-capture-originals-only.response.json", "state-live.response.json", "state-live-manual.response.json",
    "state-live-settings-pending.response.json", "state-live-pixel-scale.response.json"};

std::size_t undecided_focus_actions = 0;

// The reason the session gives all three actions of a focus row before it asks the focus entrance (WpdCameraAgentV3Session::FocusRow),
// in its order. A settings write that is not confirmed is not in any state fixture. Nothing when the entrance decides.
std::optional<text::FocusReason> SessionFocusReason(const JsonValue& state, const JsonValue& row) {
    using Why = text::FocusReason;
    if (CaptureInProgress(StringField(Field(state, "capture"), "status"))) return Why::CaptureRunning;
    if (!FoundCamerasLive(state)) return Why::LiveStopped;
    const auto& age = Field(CameraOf(state, StringField(row, "alias")), "frameAgeMs");
    if (age.kind == JsonKind::null_value || std::stoul(age.string) >= 2000U) return Why::WaitingForFrame;
    return std::nullopt;
}

void CheckFocus(const JsonValue& state, std::string_view fixture) {
    const bool undecided = std::find(kUndecidedLiveFocusRows.begin(), kUndecidedLiveFocusRows.end(), fixture) !=
        kUndecidedLiveFocusRows.end();
    for (const auto& row : Field(state, "focus").array) {
        // A camera that was not found when Live started (#460) says so in its three actions, instead of saying that Live is stopped.
        if (CameraNotFound(state, CameraOf(state, StringField(row, "alias")))) {
            Require(!undecided, "a fixture listed as undecided has a camera that was not found");
            for (const char* key : {"autoFocus", "near", "far"}) {
                const auto& action = Field(row, key);
                Require(!Field(action, "allowed").boolean, "the session refuses the focus action of a camera that was not found");
                CheckText(text::kCameraNotFoundText, StringField(action, "reason"));
            }
            continue;
        }
        const auto reason = SessionFocusReason(state, row);
        Require(!undecided || !reason, "a fixture listed as undecided has a focus row that the session decides");
        for (const char* key : {"autoFocus", "near", "far"}) {
            const auto& action = Field(row, key);
            if (reason) {
                Require(!Field(action, "allowed").boolean, "the session refuses this focus action");
                CheckText(text::DescribeFocusReason(*reason), StringField(action, "reason"));
            } else if (undecided) {
                ++undecided_focus_actions;
            } else {
                // The entrance offered the action and the session left it as it was.
                Require(Field(action, "allowed").boolean, "a focus action refused by the entrance is not in a decided fixture");
                CheckText({}, StringField(action, "reason"));
            }
        }
    }
}

void CheckCapture(const JsonValue& state) {
    const auto& capture = Field(state, "capture");
    const auto status = StringField(capture, "status");
    // The session writes the progress row of a capture that runs, then the settings warning of the settings panel. Nothing else.
    std::vector<text::Row> expected_rows;
    if (status == "stoppingLive") expected_rows.push_back(text::DescribeProgress(text::Progress::StoppingLive));
    else if (status == "capturing") expected_rows.push_back(text::DescribeProgress(text::Progress::Capturing));
    else if (status == "composing") expected_rows.push_back(text::DescribeProgress(text::Progress::Composing));
    for (const auto& row : Field(Field(state, "settings"), "rows").array) {
        if (StringField(row, "kind") != "settingsWarning") continue;
        expected_rows.push_back({"settingsWarning", std::string(StringField(row, "text"))});
    }
    // M-18 (#453): a state with both cameras stopped, no capture status and a pressable StartLive carries the liveIdle row, after the
    // settings warning. A state with no capture under way and a camera that is still starting carries the liveStarting row in its place;
    // the fixture is written at the moment the start was sent, so its seconds are 0.
    bool starting = false;
    for (const auto& camera : Field(state, "cameras").array) starting = starting || StringField(camera, "state") == "starting";
    if (!CaptureInProgress(status) && starting) {
        expected_rows.push_back({text::kLiveStartingRowKind, text::LiveStartingRowText(text::LiveElapsedText(0.0))});
    } else if (status == "none" && AllCameras(state, "stopped") && Field(PressOf(state, "StartLive"), "allowed").boolean) {
        expected_rows.push_back({text::kLiveIdleRowKind, std::string(text::kLiveIdleRowText)});
    }
    // A session on one camera (#460) says why the other camera is not shown, after the rows above and while no capture runs.
    if (!CaptureInProgress(status) && OneCameraState(state)) {
        expected_rows.push_back({text::kCameraMissingRowKind, std::string(text::kCameraMissingRowText)});
    }
    // The drawingSwap row follows the mark of the position machine, which the state does not carry. A fixture that has it has it as the
    // last row, with no capture under way and with the one sentence of capture_stage_text; no other place and no other sentence passes.
    const auto& written_rows = Field(capture, "rows").array;
    if (!CaptureInProgress(status) && !written_rows.empty() &&
        StringField(written_rows.back(), "kind") == text::kDrawingSwapRowKind) {
        expected_rows.push_back({text::kDrawingSwapRowKind, std::string(text::kDrawingSwapRowText)});
        // The row advises the press of 自動調整, so a state that has it has that press allowed.
        Require(Field(PressOf(state, "AutoAdjust"), "allowed").boolean, "a state with the drawingSwap row allows the press of AutoAdjust");
    }
    CheckRows(expected_rows, written_rows);
    CheckText(CaptureRefusalReason(state), StringField(Field(capture, "allowed"), "reason"));

    const auto& result = Field(capture, "result");
    if (result.kind == JsonKind::null_value) return;
    const auto kind = StringField(result, "kind");
    const auto camera_side = StringField(result, "cameraSide");
    using Reason = text::ResultReason;
    Reason reason;
    if (kind == "composite") {
        const auto correction = StringField(Field(result, "record"), "photoCorrection");
        reason = camera_side == "deadline" ? Reason::Deadline :
            correction == "corrected" ? Reason::CorrectedComposite : Reason::Composite;
    } else if (kind == "originalsOnly") {
        bool calibrate = false;
        for (const auto& choice : Field(result, "choices").array) calibrate = calibrate || choice.string == "calibrate";
        reason = calibrate ? Reason::NoCondition : Reason::CoverageShort;
    } else if (camera_side == "uncertain") reason = Reason::CaptureUncertain;
    else if (camera_side == "failed") reason = Reason::NoPhotograph;
    else if (camera_side == "notSent") {
        reason = StringField(Field(state, "settings"), "status") == "mismatch" ?
            Reason::SettingsMismatch : Reason::RegistrationOrWriteHold;
    } else throw std::runtime_error("unknown capture result in fixture");

    auto actual = text::DescribeResult(reason);
    if (kind == "composite" && !Field(state, "holds").array.empty()) {
        auto notice = text::DescribeResult(Reason::HoldNotice);
        actual.push_back(std::move(notice.front()));
    }
    std::vector<JsonValue> expected;
    std::size_t unconfirmed_rows = 0;
    std::size_t revision_rows = 0;
    std::size_t live_held_rows = 0;
    std::size_t live_stopped_rows = 0;
    std::size_t unapproved_rows = 0;
    for (const auto& row : Field(result, "rows").array) {
        const auto row_kind = StringField(row, "kind");
        if (row_kind == text::kSettingsUnapprovedRowKind) {
            ++unapproved_rows;
            CheckText(text::kSettingsUnapprovedRowText, StringField(row, "text"));
            continue;
        }
        if (row_kind == text::kLiveHeldRowKind) {
            ++live_held_rows;
            continue;
        }
        if (row_kind == text::kLiveStoppedRowKind) {
            ++live_stopped_rows;
            continue;
        }
        if (row_kind == "unconfirmed") {
            ++unconfirmed_rows;
            continue;
        }
        if (row_kind == "revision") {
            ++revision_rows;
            continue;
        }
        if (row_kind != "seam" && row_kind != "correction") expected.push_back(row);
    }
    CheckRows(actual, expected);

    // The warning of a pair capture whose settings were not approved (#458) stands at most once, and only in a result whose shutters were
    // sent: a capture that stopped before its shutters says why it stopped instead.
    Require(unapproved_rows <= 1U, "the settingsUnapproved row stands at most once in a result");
    Require(unapproved_rows == 0U || camera_side != "notSent", "a capture that sent no shutter has the settingsUnapproved row");

    // The row that says Live View is held (#449) is not a row of the result itself: the session adds it to the state that it writes, once,
    // as the last row, with the one sentence of capture_stage_text.
    Require(live_held_rows <= 1U, "the liveHeld row stands at most once in a result");
    if (live_held_rows == 1U) {
        const auto& rows = Field(result, "rows").array;
        Require(StringField(rows.back(), "kind") == text::kLiveHeldRowKind, "the liveHeld row is the last row of the result");
        CheckText(text::kLiveHeldRowText, StringField(rows.back(), "text"));
    }

    // The row that says Live View stays stopped (#453) is added the same way, as the last row, and never beside the liveHeld row.
    Require(live_stopped_rows <= 1U, "the liveStopped row stands at most once in a result");
    Require(live_held_rows + live_stopped_rows <= 1U, "the liveHeld row and the liveStopped row stand in the same result");
    if (live_stopped_rows == 1U) {
        const auto& rows = Field(result, "rows").array;
        Require(StringField(rows.back(), "kind") == text::kLiveStoppedRowKind, "the liveStopped row is the last row of the result");
        CheckText(text::kLiveStoppedRowText, StringField(rows.back(), "text"));
    }

    // A result that shows a composite image says that the composite is unconfirmed, in the row after the result sentence, with the sentence
    // of the live composite band. A result without a composite image has no such row.
    bool composite_image = false;
    for (const auto& image : Field(result, "images").array) composite_image = composite_image || StringField(image, "role") == "composite";
    Require(composite_image == (kind == "composite"), "a result has a composite image exactly when its kind is composite");
    Require(unconfirmed_rows == (composite_image ? 1U : 0U), "an unconfirmed row stands once in a result with a composite image and never in one without");
    if (composite_image) {
        const auto& rows = Field(result, "rows").array;
        Require(rows.size() >= 2U && StringField(rows[0], "kind") == "result" && StringField(rows[1], "kind") == "unconfirmed",
            "the unconfirmed row is the second row of a result with a composite image");
        CheckText(text::AgentUnconfirmedRowText(), StringField(rows[1], "text"));
    }

    // A composite made again from the saved photos has the field revision, as the last field of the result, and one row of the kind
    // "revision" right after the unconfirmed row; every other result has neither.
    const bool has_revision = result.object.count("revision") != 0U;
    Require(revision_rows == (has_revision ? 1U : 0U), "a revision row stands once in a result with a version and never in one without");
    if (has_revision) {
        Require(kind == "composite" && composite_image, "a version is there only for a composite with an image");
        const auto& version = Field(result, "revision");
        Require(version.kind == JsonKind::number && !version.string.empty() &&
                    version.string.find_first_not_of("0123456789") == std::string::npos,
            "the version is a whole number");
        const auto number = std::stoul(version.string);
        Require(number >= 2U && number <= 999U, "the version of a made-again composite is from 2 to 999");
        const auto& rows = Field(result, "rows").array;
        Require(rows.size() >= 3U && StringField(rows[2], "kind") == "revision", "the revision row is the third row, right after the unconfirmed row");
        CheckText(text::AgentRevisionRowText(static_cast<std::uint32_t>(number)), StringField(rows[2], "text"));
        Require(IsWpdAgentV3DisplayText(StringField(rows[2], "text")), "the revision row is a displayed sentence of the pipe");
    }

    bool has_deadline_warning = false;
    for (const auto& warning : Field(result, "warnings").array) {
        const auto code = StringField(warning, "code");
        if (code != "capture-deadline") continue;
        Require(!has_deadline_warning && code == text::kDeadlineWarning.code, "invalid deadline warning code");
        has_deadline_warning = true;
        CheckText(text::kDeadlineWarning.text, StringField(warning, "text"));
    }
    Require(has_deadline_warning == (reason == Reason::Deadline), "wrong deadline warning presence");
}

void CheckPressRefusals(const fs::path& root) {
    const auto hello = ReadFixture(root / "hello.response.json");
    const auto index = ReadFixture(root / "index.json");
    const auto& codes = Field(index, "pressNotAllowedCodes").array;
    const auto& refusals = Field(Field(hello, "payload"), "pressRefusals").array;
    Require(codes.size() == 17 && refusals.size() == codes.size(), "wrong fixture refusal count");
    Require(text::kPressRefusals.size() == codes.size(), "wrong generated refusal count");
    for (std::size_t i = 0; i < codes.size(); ++i) {
        const auto& entry = text::kPressRefusals[i];
        Require(entry.code == codes[i].string && entry.code == StringField(refusals[i], "code"), "wrong refusal order");
        for (std::size_t earlier = 0; earlier < i; ++earlier) {
            Require(entry.code != text::kPressRefusals[earlier].code, "duplicate refusal code");
        }
        CheckText(entry.text, StringField(refusals[i], "text"));
    }
    std::size_t rejected_presses = 0;
    for (const auto& file : fs::directory_iterator(root)) {
        const auto name = file.path().filename().string();
        if (!name.starts_with("refuse-") || !name.ends_with(".response.json")) continue;
        const auto response = ReadFixture(file.path());
        if (StringField(response, "resultCode") != "PressNotAllowed") continue;
        const auto code = StringField(Field(response, "payload"), "code");
        std::size_t found = 0;
        for (const auto& entry : text::kPressRefusals) found += (entry.code == code);
        Require(found == 1, "press refusal response has no matching text");
        ++rejected_presses;
    }
    Require(rejected_presses > 0, "no rejected presses in fixture set");
}

void CheckCombinedRecoveryText() {
    constexpr auto recovery = text::HoldRecovery::PowerCycleAndCardCheck;
    const auto camera = text::DescribeHold(text::HoldKind::PowerCycle, text::HoldCause::InFlight, "CAM-B", recovery);
    Require(camera.has_value(), "combined recovery omitted the camera hold");
    CheckText(camera->rows[0].text,
        "CAM-B: 前の撮影が終わったか確かめられません。カメラの中に写真が残っているかもしれません。", true);
    CheckText(camera->rows[1].text,
        "CAM-B の電源を切って入れ直し、CAM-B の本体でカードの中を確かめてから、下のボタンを押してください。"
        "両方を済ませるまで撮影できません。", true);
    CheckText(camera->result_rows[1].text,
        "CAM-B の電源を切って入れ直し、CAM-B の本体でカードの中を確かめてから、準備の画面の"
        "『CAM-B の電源を入れ直し、カードの中を確かめました』を押してください。両方を済ませるまで撮影できません。", true);
    CheckText(camera->action, "CAM-B の電源を入れ直し、カードの中を確かめました", true);
    CheckText(camera->confirm.text,
        "CAM-B の電源を切って入れ直し、CAM-B の本体でカードの中を確かめましたか。"
        "押すと、このカメラの止めを解きます。このアプリはカードの写真を消しません。", true);
    CheckText(camera->confirm.accept, "両方済ませた");
    CheckText(camera->confirm.cancel, "まだ");

    const auto group = text::DescribeHold(text::HoldKind::RegistrationChanged, std::nullopt, {}, recovery);
    Require(group.has_value(), "combined recovery omitted the group hold");
    CheckText(group->rows[1].text,
        "前の登録で保留が残ったカメラも含め、対象のカメラすべての電源を切って入れ直し、"
        "各カメラ本体でカードの中を確かめてから、下のボタンを押してください。"
        "両方を済ませるまで撮影できません。");
    CheckText(group->result_rows[1].text,
        "前の登録で保留が残ったカメラも含め、対象のカメラすべての電源を切って入れ直し、"
        "各カメラ本体でカードの中を確かめてから、準備の画面の"
        "『対象のカメラすべての電源を入れ直し、カードの中を確かめました』を押してください。"
        "両方を済ませるまで撮影できません。");
    CheckText(group->action, "対象のカメラすべての電源を入れ直し、カードの中を確かめました");
    CheckText(group->confirm.text,
        "前の登録で保留が残ったカメラも含め、対象のカメラすべての電源を切って入れ直し、"
        "各カメラ本体でカードの中を確かめましたか。"
        "押すと、止めを解いて今の登録で新しく作ります。このアプリはカードの写真を消しません。");
    CheckText(group->confirm.accept, "両方済ませた");
    CheckText(group->confirm.cancel, "まだ");
}

// #466: a power-cycle hold of a camera that has no card-check record asks for the power cycle alone. The sentence names no card step, and
// the action and the confirmation do not either; the row ends on the instruction to press the button.
void CheckPowerCycleOnlyText() {
    const auto camera = text::DescribeHold(text::HoldKind::PowerCycle, text::HoldCause::InFlight, "CAM-B", text::HoldRecovery::Standard);
    Require(camera.has_value(), "power-cycle-only recovery omitted the camera hold");
    CheckText(camera->rows[1].text,
        "CAM-B の電源を切って入れ直してから、下のボタンを押してください。押すまで撮影はできません。", true);
    CheckText(camera->result_rows[1].text,
        "CAM-B の電源を切って入れ直してから、準備の画面の『CAM-B の電源を入れ直しました』を押してください。"
        "押すまで撮影はできません。", true);
    CheckText(camera->action, "CAM-B の電源を入れ直しました", true);
    CheckText(camera->confirm.text,
        "CAM-B の電源を切って入れ直しましたか。押すと、この止めを解いて撮影できるようにします。", true);
    CheckText(camera->confirm.accept, "入れ直した");
    CheckText(camera->confirm.cancel, "まだ");
    const std::array<std::string_view, 4> sentences{camera->rows[1].text, camera->result_rows[1].text, camera->action, camera->confirm.text};
    for (const std::string_view sentence : sentences) {
        Require(sentence.find("カード") == std::string_view::npos, "power-cycle-only text names the card step");
    }
}

void CheckAdditionalText() {
    using Notice = text::LocalNotice;
    CheckText(text::AgentUnconfirmedRowText(), "未確認　正式の校正がまだ無いため、品質の保証には使えません");
    CheckText(text::AgentRevisionRowText(2U), "保存した 2 枚の写真から作り直した合成です（版 2）");
    CheckText(text::AgentRevisionRowText(999U), "保存した 2 枚の写真から作り直した合成です（版 999）");
    Require(IsWpdAgentV3DisplayText(text::AgentRevisionRowText(999U)), "the revision row is a displayed sentence of the pipe");
    CheckText(text::DescribeLocalNotice(Notice::RecordingDestination, "CAM-B"),
        "CAM-B の本体の設定を確かめてください。このアプリはカメラの設定を変えません。", true);
    CheckText(text::DescribeLocalNotice(Notice::ImportIncomplete, "CAM-B"),
        "CAM-B: 写真を取り込みきれませんでした。カメラの中に写真が残っているかもしれません。"
        "CAM-B の電源を切って入れ直し、撮影用アプリの準備の画面で『CAM-B の電源を入れ直しました』を押すまで、この画面でも撮影できません。", true);
    CheckText(text::DescribeLocalNotice(Notice::ObjectAtPreflight, "CAM-B"),
        "CAM-B: カメラに前の写真の知らせが残っていました。写真が残っているかもしれないので、"
        "CAM-B の電源を切って入れ直し、撮影用アプリの準備の画面で『CAM-B の電源を入れ直しました』を押すまで撮影できません。", true);
    CheckText(text::DescribeLocalNotice(Notice::CameraHeld, "CAM-B"),
        "CAM-B は前の撮影の確かめ待ちです。撮影用アプリの準備の画面で『CAM-B の電源を入れ直しました』を押すまで、この画面では撮影できません。", true);
    Require(text::DescribeLocalNotice(Notice::CameraHeld, "CAM-AA").empty(), "local notice accepted invalid alias");
    Require(!text::DescribeHold(text::HoldKind::PowerCycle, text::HoldCause::CardImage, "CAM-B"), "power cycle accepted card cause");
    Require(!text::DescribeHold(text::HoldKind::PowerCycle, text::HoldCause::InFlight, "CAM-AA"), "hold accepted invalid alias");
    Require(!text::DescribeHold(text::HoldKind::UnknownRecord, std::nullopt, "CAM-B"), "group hold accepted an alias");
    for (const auto cause : {text::HoldCause::ObjectAfterFailure, text::HoldCause::ObjectAtPreflight}) {
        const auto extra_hold = text::DescribeHold(text::HoldKind::PowerCycle, cause, "CAM-A");
        Require(extra_hold.has_value() && WpdAgentV2TextMentionsCameraAlias(extra_hold->rows[0].text),
            "camera hold omitted its authorized alias");
        CheckText(extra_hold->rows[0].text, extra_hold->result_rows[0].text, true);
    }
    CheckText(text::DescribeResult(text::ResultReason::SaveUnavailable).at(0).text,
        "保存先に書けなかったため、つないだ画像を作れませんでした");
    // #466 (drafts that replace approved sentences): each says what happened and what to do next.
    CheckText(text::DescribeResult(text::ResultReason::StoppedBeforeCapture).at(0).text,
        "撮影が始まる前に止まりました。シャッターは送っていません。もう一度［撮影］を押してください。続く時は、カメラの USB と電源を確かめてください");
    CheckText(text::DescribeResult(text::ResultReason::RecordingDestination).at(1).text,
        "カメラ本体の記録先の設定を確かめてください。このアプリはカメラの設定を変えません。本体で直してから、もう一度［撮影］を押してください");
    CheckText(text::DescribeResult(text::ResultReason::SettingsMismatch).at(1).text,
        "2 台の撮影の設定が違います。［設置・校正］のカメラの設定で、左右を同じ設定にしてから、もう一度［撮影］を押してください");
    CheckText(text::DescribeResult(text::ResultReason::RegistrationOrWriteHold).at(1).text,
        "設定の書き込みの確かめが済んでいません。［設置・校正］を開いて設定の確かめを済ませてから、もう一度［撮影］を押してください");
    CheckText(text::DescribeResult(text::ResultReason::NoPhotograph).at(0).text,
        "撮影できませんでした。原因は分かっていません。次の順に確かめてから、もう一度［撮影］を押してください。①カメラの電源と USB ②［両方AF］でピントを合わせる");
    CheckText(text::DescribeResult(text::ResultReason::CaptureUncertain).at(0).text,
        "撮影が終わったか確かめられませんでした。カメラの電源を切って入れ直してから、もう一度［撮影］を押してください。止めの表示が出ている時は、その手順を先に行ってください");
    CheckText(text::DescribeResult(text::ResultReason::HoldNotice).at(0).text,
        "撮影の後、カメラの知らせを最後まで読めませんでした。このまま撮影はできません。カメラの電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください");
    // Every sentence of a failed capture names a next step: the press of the capture button, or the steps of a hold.
    for (const auto reason : {text::ResultReason::NoPhotograph, text::ResultReason::StoppedBeforeCapture, text::ResultReason::CaptureUncertain,
             text::ResultReason::HoldNotice, text::ResultReason::SettingsMismatch, text::ResultReason::RegistrationOrWriteHold,
             text::ResultReason::RecordingDestination}) {
        const auto rows = text::DescribeResult(reason);
        Require(!rows.empty() && rows.back().text.find("［撮影］") != std::string::npos,
            "the last row of a failed capture says what to press next");
        for (const auto& row : rows) Require(IsWpdAgentV3DisplayText(row.text), "a row of a failed capture is not a displayed sentence of the pipe");
    }
    // #466 (drafts): the sentences of a silent failure and of a mark that is kept for it. They say what reached the Agent and what to do, in
    // the order of the hold's steps, and never say that no photograph was made or that no shutter was cut.
    for (const std::string_view camera : {std::string_view("左のカメラ"), std::string_view("右のカメラ")}) {
        const std::vector<std::string> silent{
            std::string(text::kNoPhotographKnownDraft), std::string(text::kQuietHoldSentDraft), std::string(text::kQuietHoldNotSentDraft),
            text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::NoPhotographNotice, camera),
            text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::RepeatedSilentFailure, camera),
            text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::LateNotice, camera)};
        for (const auto& sentence : silent) {
            Require(IsWpdAgentV3DisplayText(sentence), "a sentence of a silent failure is not a displayed sentence of the pipe");
            for (const std::string_view claim : {std::string_view("撮れていません"), std::string_view("撮影できませんでした"),
                     std::string_view("シャッターは切れていません"), std::string_view("シャッターが切れませんでした")})
                Require(sentence.find(claim) == std::string::npos, "a sentence of a silent failure says that no photograph was made");
        }
        for (const auto reason : {text::QuietHoldReason::RepeatedSilentFailure, text::QuietHoldReason::LateNotice}) {
            const auto sentence = text::DescribeQuietHoldBodyDraft(reason, camera);
            // The steps of the hold, for that camera, in order: power off and on, release on the preparation screen, press the capture button.
            const auto off_on = sentence.find(std::string(camera) + "の電源を切って入れ直し");
            const auto release = sentence.find("準備の画面で止めを解いてから");
            const auto press = sentence.find("もう一度［撮影］を押してください");
            Require(off_on != std::string::npos && release != std::string::npos && press != std::string::npos && off_on < release && release < press,
                "the sentence of a kept mark gives the steps of the hold in order");
        }
        // Each body has its own sentence: the reasons differ.
        Require(text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::RepeatedSilentFailure, camera) !=
                text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::LateNotice, camera),
            "the two reasons of a kept mark say the same sentence");
    }
    Require(text::DescribeQuietHoldHeadlineDraft(true) == text::kQuietHoldSentDraft && text::DescribeQuietHoldHeadlineDraft(false) == text::kQuietHoldNotSentDraft,
        "the headline of a kept mark follows whether a shutter was sent");
    // The sentences that name a camera, with the longest words that a screen gives a camera (a side and a place in the registered order),
    // stay inside the 512 bytes of a displayed sentence once the press of one camera (48 bytes longer than the press of ［撮影］) is in them.
    for (const std::string_view camera : {std::string_view("左のカメラ"), std::string_view("右のカメラ"), std::string_view("左側のカメラ"),
             std::string_view("右側のカメラ"), std::string_view("1 台目のカメラ"), std::string_view("2 台目のカメラ")}) {
        std::vector<text::Row> rows{
            {"result", text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::OutOfFocus, camera)},
            {"result", text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::NoPhotographNotice, camera)},
            {"result", text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::RepeatedSilentFailure, camera)},
            {"result", text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::LateNotice, camera)}};
        text::AdaptRowsToOneCameraShotDraft(rows);
        for (const auto& row : rows) {
            Require(row.text.find("［撮影］") == std::string::npos && row.text.size() <= kWpdAgentMaxTextBytes && IsWpdAgentV3DisplayText(row.text),
                "a sentence of a failed capture of one camera is too long or names the capture button");
        }
    }
    // A calibration shot is taken with the buttons of the calibration screen: its rows do not name the button of the capture screen.
    for (const auto reason : {text::ResultReason::NoPhotograph, text::ResultReason::StoppedBeforeCapture, text::ResultReason::CaptureUncertain,
             text::ResultReason::HoldNotice}) {
        auto rows = text::DescribeResult(reason);
        text::AdaptRowsToCalibrationShotDraft(rows);
        for (const auto& row : rows) {
            Require(row.text.find("［撮影］を押してください") == std::string::npos &&
                    row.text.find("校正の画面に戻って、もう一度撮影してください") != std::string::npos &&
                    IsWpdAgentV3DisplayText(row.text),
                "a row of a failed calibration shot names the capture screen's button or is not a displayed sentence");
        }
    }
    {
        auto rows = text::DescribeResult(text::ResultReason::StoppedBeforeCapture);
        const auto before = rows.at(0).text;
        text::AdaptRowsToCalibrationShotDraft(rows);
        Require(rows.at(0).text == "撮影が始まる前に止まりました。シャッターは送っていません。校正の画面に戻って、もう一度撮影してください。続く時は、カメラの USB と電源を確かめてください" &&
                before != rows.at(0).text,
            "the calibration form of a sentence changes only the press");
    }
    // A capture of one camera is started with the button of that camera: ［撮影］ cannot be pressed while only one camera shows, so the
    // rows that a pair capture and a capture of one camera share name that button instead (#466, a draft). The words are pinned here as
    // they are written, not through the constant.
    constexpr std::string_view one_camera_press = "もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください";
    Require(text::kPressCaptureOneCameraDraft == one_camera_press, "the press of a capture of one camera changed");
    Require(IsWpdAgentV3DisplayText(std::string(one_camera_press)) && !WpdAgentV2TextMentionsCameraAlias(one_camera_press) &&
            one_camera_press.find("CAM-") == std::string_view::npos && one_camera_press.find("［撮影］") == std::string_view::npos,
        "the press of a capture of one camera is not a displayed sentence of the pipe, names an alias or names the capture button");
    for (const auto reason : {text::ResultReason::NoPhotograph, text::ResultReason::StoppedBeforeCapture, text::ResultReason::CaptureUncertain,
             text::ResultReason::HoldNotice, text::ResultReason::SettingsMismatch, text::ResultReason::RegistrationOrWriteHold,
             text::ResultReason::RecordingDestination}) {
        auto rows = text::DescribeResult(reason);
        text::AdaptRowsToOneCameraShotDraft(rows);
        Require(!rows.empty() && rows.back().text.find(one_camera_press) != std::string::npos,
            "the last row of a failed capture of one camera does not name the button of that camera");
        for (const auto& row : rows) {
            Require(row.text.find(text::kPressCaptureDraft) == std::string::npos && row.text.find("［撮影］") == std::string::npos &&
                    IsWpdAgentV3DisplayText(row.text) && row.text.size() <= kWpdAgentMaxTextBytes && !WpdAgentV2TextMentionsCameraAlias(row.text) &&
                    row.text.find('\\') == std::string::npos && row.text.find("//") == std::string::npos,
                "a row of a failed capture of one camera names the capture button or is not a displayed sentence");
        }
    }
    {
        auto rows = text::DescribeResult(text::ResultReason::StoppedBeforeCapture);
        text::AdaptRowsToOneCameraShotDraft(rows);
        Require(rows.at(0).text == "撮影が始まる前に止まりました。シャッターは送っていません。もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください。続く時は、カメラの USB と電源を確かめてください",
            "the one-camera form of a sentence changes only the press");
        // A row that holds the step twice says the button twice, a row that does not hold it stays as it is, and the change is made once.
        std::vector<text::Row> twice{{"result", std::string(text::kPressCaptureDraft) + "。それでも続く時は、" + std::string(text::kPressCaptureDraft)},
            {"result", "押す物の無い行"}};
        text::AdaptRowsToOneCameraShotDraft(twice);
        Require(twice[0].text == std::string(one_camera_press) + "。それでも続く時は、" + std::string(one_camera_press) && twice[1].text == "押す物の無い行",
            "the one-camera form did not change every place of the press or changed a row that has none");
        const auto once = twice;
        text::AdaptRowsToOneCameraShotDraft(twice);
        Require(twice[0].text == once[0].text && twice[1].text == once[1].text, "the one-camera form changes a row again when it is applied twice");
    }
}

// A sentence that the stage 3 Agent sends in a row of a result or of the progress: the rules of the text of the capture stage, and the
// rules of a displayed sentence of the pipe (no alias, no path, no time, no date, no run id, at most 512 bytes).
void CheckDisplayRow(const text::Row& actual, std::string_view expected_kind, std::string_view expected_text) {
    Require(actual.kind == expected_kind, "one-camera row kind differs from the expected kind");
    CheckText(actual.text, expected_text);
    Require(IsWpdAgentV3DisplayText(actual.text), "one-camera row is not a displayed sentence of the pipe");
}

// The row of a result that is shown while Live View is held stopped (#449), pinned as the owner agreed it: the kind and the sentence are the
// ones of the document, the sentence is a displayed sentence of the pipe, and no alias, run id, path or time is in it.
void CheckLiveHeldRow() {
    Require(text::kLiveHeldRowKind == "liveHeld", "the kind of the row that says Live View is held changed");
    CheckText(std::string(text::kLiveHeldRowText), "確認の間はカメラを止めています。［撮り直す］で映像に戻ります。");
    Require(IsWpdAgentV3DisplayText(std::string(text::kLiveHeldRowText)), "the liveHeld row is not a displayed sentence of the pipe");
    Require(text::kLiveHeldRowText.find("CAM-") == std::string_view::npos && text::kLiveHeldRowText.find("run-") == std::string_view::npos,
        "the liveHeld row names a camera or a run");
    Require(text::kLiveHeldRowKind != text::kNoCompositeRowKind, "the liveHeld row has the kind of another row");
}

// The row of a result that leaves Live View stopped and keeps no start (#453): the kind and the sentence are the ones of the document, the
// sentence is a displayed sentence of the pipe, no alias or run id is in it, and the kind is not the kind of another row of a result.
void CheckLiveStoppedRow() {
    Require(text::kLiveStoppedRowKind == "liveStopped", "the kind of the row that says Live View stays stopped changed");
    CheckText(std::string(text::kLiveStoppedRowText),
        "この結果では、［撮り直す］を押しても映像は戻りません。映像に戻すには［ライブを始める］を押してください。");
    Require(IsWpdAgentV3DisplayText(std::string(text::kLiveStoppedRowText)), "the liveStopped row is not a displayed sentence of the pipe");
    Require(text::kLiveStoppedRowText.find("CAM-") == std::string_view::npos && text::kLiveStoppedRowText.find("run-") == std::string_view::npos,
        "the liveStopped row names a camera or a run");
    // A row kind of the pipe is 1 to 32 ASCII letters.
    Require(!text::kLiveStoppedRowKind.empty() && text::kLiveStoppedRowKind.size() <= 32U &&
            std::all_of(text::kLiveStoppedRowKind.begin(), text::kLiveStoppedRowKind.end(),
                [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }),
        "the liveStopped kind is not the shape of a row kind of the pipe");
    Require(text::kLiveStoppedRowKind != text::kLiveHeldRowKind && text::kLiveStoppedRowKind != text::kNoCompositeRowKind,
        "the liveStopped row has the kind of another row");
    Require(text::kLiveStoppedRowText != text::kLiveHeldRowText, "the liveStopped row has the sentence of the liveHeld row");
}

// The rows of the Live View state added by M-18 (#453): liveStarting while a camera starts, liveIdle while both cameras are stopped, and
// drawingSwap after a closed pair result. The kinds and sentences are the ones of the document, each sentence is a displayed sentence of
// the pipe, no alias or run id is in it, and the three kinds differ from each other and from the kinds of the other rows.
void CheckLiveStateRows() {
    Require(text::kLiveStartingRowKind == "liveStarting" && text::kLiveIdleRowKind == "liveIdle" && text::kDrawingSwapRowKind == "drawingSwap",
        "the kind of a row of the Live View state changed");
    CheckText(std::string(text::kLiveIdleRowText), "ライブは止まっています。［ライブを始める］で始まります");
    CheckText(std::string(text::kDrawingSwapRowText), "図面を入れ替えた時は、手を離してから［自動調整］を押し、それから撮影してください");
    CheckText(text::LiveStartingRowText("7 秒"), "ライブを始めています（7 秒）");
    CheckText(text::LiveStartingRowText("1 分 5 秒"), "ライブを始めています（1 分 5 秒）");

    const std::string sentences[] = {std::string(text::kLiveIdleRowText), std::string(text::kDrawingSwapRowText),
        text::LiveStartingRowText("7 秒"), text::LiveStartingRowText("1 分 5 秒")};
    for (const auto& sentence : sentences) {
        Require(IsWpdAgentV3DisplayText(sentence), "a sentence of a Live View state row is not a displayed sentence of the pipe");
        Require(sentence.find("CAM-") == std::string::npos && sentence.find("run-") == std::string::npos,
            "a sentence of a Live View state row names a camera or a run");
    }

    const std::string_view kinds[] = {text::kLiveStartingRowKind, text::kLiveIdleRowKind, text::kDrawingSwapRowKind};
    for (const auto kind : kinds) {
        // A row kind of the pipe is 1 to 32 ASCII letters.
        Require(!kind.empty() && kind.size() <= 32U &&
                std::all_of(kind.begin(), kind.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }),
            "a kind of a Live View state row is not the shape of a row kind of the pipe");
        Require(kind != text::kLiveHeldRowKind && kind != text::kLiveStoppedRowKind && kind != text::kNoCompositeRowKind,
            "a Live View state row has the kind of another row");
    }
    Require(kinds[0] != kinds[1] && kinds[1] != kinds[2] && kinds[0] != kinds[2], "two Live View state rows have the same kind");
    Require(text::kLiveIdleRowText != text::kLiveStoppedRowText && text::kLiveIdleRowText != text::kLiveHeldRowText,
        "the liveIdle row has the sentence of another Live View row");
}

// #426: the texts of the capture that borrows the Live View sessions that stay open. The progress row while the Live View workers are asked
// to pause is a sentence of its own with the kind of every progress row, and the row of a capture that stops Live View says what it said
// before. The row "liveClosedCapture" (a capture taken with Live View stopped first, because the open sessions could not be borrowed) has
// the kind and the sentence that were agreed, byte for byte. The sentence holds the press of the capture once, so a calibration shot and a
// capture of one camera say it with their own press, and each form is still a displayed sentence of the pipe.
void CheckLiveOpenCaptureText() {
    const auto check_row = [](const text::Row& actual, std::string_view expected_kind, std::string_view expected_text) {
        Require(actual.kind == expected_kind, "a row of the capture with Live View open has another kind");
        CheckText(actual.text, expected_text);
        Require(IsWpdAgentV3DisplayText(actual.text), "a row of the capture with Live View open is not a displayed sentence of the pipe");
        Require(actual.text.find("CAM-") == std::string::npos && actual.text.find("run-") == std::string::npos,
            "a row of the capture with Live View open names a camera or a run");
    };
    const auto holding = text::DescribeProgress(text::Progress::HoldingLive);
    check_row(holding, "progress", "映像を一時止めて、撮影の準備をしています");
    check_row(text::DescribeProgress(text::Progress::StoppingLive), "progress", "ライブを止めています");
    for (const auto other : {text::Progress::StoppingLive, text::Progress::Capturing, text::Progress::Composing, text::Progress::CapturingOne})
        Require(holding.text != text::DescribeProgress(other).text, "the progress of the hold is the sentence of another progress");

    Require(text::kLiveClosedCaptureRowKind == "liveClosedCapture", "the kind of the row of a capture taken with Live View stopped changed");
    const auto row = text::DescribeLiveClosedCapture();
    check_row(row, "liveClosedCapture",
        "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度［撮影］を押してください。");
    Require(row.kind == text::kLiveClosedCaptureRowKind && row.text == text::kLiveClosedCaptureRowText,
        "the row of a capture taken with Live View stopped is not made from its kind and its sentence");
    // A row kind of the pipe is 1 to 32 ASCII letters.
    const auto kind = text::kLiveClosedCaptureRowKind;
    Require(!kind.empty() && kind.size() <= 32U &&
            std::all_of(kind.begin(), kind.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }),
        "the liveClosedCapture kind is not the shape of a row kind of the pipe");
    const std::string_view other_kinds[] = {text::kLiveHeldRowKind, text::kLiveStoppedRowKind, text::kNoCompositeRowKind,
        text::kSettingsUnapprovedRowKind, text::kLiveStartingRowKind, text::kLiveIdleRowKind, text::kDrawingSwapRowKind,
        text::kCameraMissingRowKind, holding.kind, "result", "settingsWarning", "holdNotice", "handNotice"};
    for (const auto other : other_kinds) Require(kind != other, "the liveClosedCapture row has the kind of another row");
    Require(row.text != text::kLiveHeldRowText && row.text != text::kLiveStoppedRowText,
        "the liveClosedCapture row has the sentence of another Live View row");

    // The press of the capture stands once in the sentence, and each adapter turns exactly that place.
    const auto press = row.text.find(text::kPressCaptureDraft);
    Require(press != std::string::npos && row.text.find(text::kPressCaptureDraft, press + 1) == std::string::npos,
        "the liveClosedCapture sentence does not hold the press of the capture once");
    std::vector<text::Row> in_calibration{row};
    text::AdaptRowsToCalibrationShotDraft(in_calibration);
    check_row(in_calibration[0], "liveClosedCapture",
        "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば、「ライブを始める」で映像を出してから AF を押して、校正の画面に戻って、もう一度撮影してください。");
    // The calibration screen has no ［撮り直す］: its form names the button that starts Live View, and the sentence of the capture screen
    // still holds the phrase that is turned (so that a change of that sentence cannot leave the button in the calibration form).
    Require(row.text.find(text::kRetakeThenLiveDraft) != std::string::npos && in_calibration[0].text.find("［撮り直す］") == std::string::npos &&
            in_calibration[0].text.find("「ライブを始める」") != std::string::npos,
        "the calibration form of the liveClosedCapture sentence names a button that the calibration screen does not have");
    std::vector<text::Row> one_camera{row};
    text::AdaptRowsToOneCameraShotDraft(one_camera);
    check_row(one_camera[0], "liveClosedCapture",
        "今回はライブを止めてから撮影しました。ピントが動いた可能性があります。写真を確かめ、ぼけていれば［撮り直す］を押し、映像が戻ってから AF を押して、もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください。");
    Require(in_calibration[0].text.find(text::kPressCaptureDraft) == std::string::npos &&
            one_camera[0].text.find(text::kPressCaptureDraft) == std::string::npos,
        "a form of the liveClosedCapture sentence still names the press of the capture screen");
    Require(in_calibration[0].text.size() <= kWpdAgentMaxTextBytes && one_camera[0].text.size() <= kWpdAgentMaxTextBytes,
        "a form of the liveClosedCapture sentence is longer than a text of the pipe");
}

// The room on the disk of the PC (#469): the reason of the capture buttons while no pair fits, the refusal row of a calibration shot that was
// pressed then, and the warning with the number of pairs. Each is a displayed sentence of the pipe, names no camera, no run and no size, and
// is the sentence that was agreed.
void CheckCaptureRoomText() {
    const auto check_sentence = [](const std::string& actual, std::string_view expected) {
        CheckText(actual, expected);
        Require(IsWpdAgentV3DisplayText(actual) && IsWpdAgentV2NonEmptyText(actual) && actual.size() <= kWpdAgentMaxTextBytes,
            "a sentence about the room on the disk is not a displayed sentence of the pipe");
        for (const std::string_view hidden : {"CAM-", "run-", "MB", "GB", "MiB", "GiB", "バイト", "\\"})
            Require(actual.find(hidden) == std::string::npos, "a sentence about the room on the disk names a camera, a run, a size or a path");
    };
    // The reason is shown before any press as well, so it does not say that a capture was not made, and it names no button.
    const std::string reason{text::kStorageFullReasonText};
    check_sentence(reason, "PC の保存先の空きが足りないため、撮影できません。PC の空きを増やしてください。");
    Require(reason.find("しませんでした") == std::string::npos && reason.find("［") == std::string::npos,
        "the reason of a full disk speaks of a press that was made, or names a button");
    check_sentence(text::DescribeStorageFullCalibrationShot(),
        "PC の保存先の空きが足りないため、撮影しませんでした。シャッターは送っていません。PC の空きを増やしてから、校正の画面に戻って、もう一度撮影してください。");

    for (const auto& [pairs, number] : std::vector<std::pair<std::uint32_t, std::string>>{{1U, "1"}, {42U, "42"}, {99U, "99"}}) {
        const auto row = text::DescribeCaptureRoomLow(pairs);
        Require(row.kind == text::kCaptureRoomLowRowKind, "the warning of the room has another kind");
        check_sentence(row.text, "PC の保存先の空きが少なくなっています。あと約 " + number + " 組で保存できなくなります。PC の空きを増やしてください。");
    }
    const auto gone = text::DescribeCaptureRoomLow(0U);
    Require(gone.kind == text::kCaptureRoomLowRowKind, "the row of a full disk has another kind");
    check_sentence(gone.text, "PC の保存先の空きが足りなくなりました。このままでは次の撮影はできません。PC の空きを増やしてください。");

    Require(text::kCaptureRoomLowRowKind == "captureRoomLow", "the kind of the warning of the room changed");
    // A row kind of the pipe is 1 to 32 ASCII letters.
    const auto kind = text::kCaptureRoomLowRowKind;
    Require(!kind.empty() && kind.size() <= 32U &&
            std::all_of(kind.begin(), kind.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }),
        "the captureRoomLow kind is not the shape of a row kind of the pipe");
    const std::string_view other_kinds[] = {text::kLiveHeldRowKind, text::kLiveStoppedRowKind, text::kNoCompositeRowKind,
        text::kSettingsUnapprovedRowKind, text::kLiveStartingRowKind, text::kLiveIdleRowKind, text::kDrawingSwapRowKind,
        text::kCameraMissingRowKind, text::kLiveClosedCaptureRowKind, "progress", "result", "settingsWarning", "holdNotice", "handNotice"};
    for (const auto other : other_kinds) Require(kind != other, "the captureRoomLow row has the kind of another row");
}

// The sentences of the one-camera capture (T15): the progress row, the three result reasons of its own with their "no composite" row, the
// reasons it shares with the pair capture, and the text of its two buttons.
void CheckOneCameraText() {
    CheckDisplayRow(text::DescribeProgress(text::Progress::CapturingOne), "progress", "1 台に撮影を送っています");
    Require(text::DescribeProgress(text::Progress::CapturingOne).text != text::DescribeProgress(text::Progress::Capturing).text,
        "the progress of one camera is the sentence of the pair");

    // The words that the Agent gives a camera in a result: the side words of a condition for two cameras, and the place in the
    // registered order while no condition is read. They are made by the function that makes the words of the level rows.
    const std::vector<std::string> registered{"CAM-A", "CAM-B"};
    const std::vector<std::string> order{"CAM-A", "CAM-B"};
    const auto word = [&](std::string_view alias, bool with_condition) {
        return WpdAgentV2PositionWord(alias, registered, with_condition ? &order : nullptr, WpdAgentV2PositionWordKind::Camera);
    };
    Require(word("CAM-A", true) == "左側のカメラ" && word("CAM-B", true) == "右側のカメラ", "side words of the cameras changed");
    Require(word("CAM-A", false) == "1 台目のカメラ" && word("CAM-B", false) == "2 台目のカメラ", "place words of the cameras changed");

    using Reason = text::OneCameraResult;
    // #466 (a draft): a capture of one camera is repeated with the button of that camera, never with ［撮影］, which cannot be pressed while
    // only one camera shows (kOneCameraPressReasonText). The words are pinned as they are written.
    constexpr std::string_view press = "もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください";
    for (const bool with_condition : {true, false}) {
        for (const std::string_view alias : {"CAM-A", "CAM-B"}) {
            const auto camera = word(alias, with_condition);
            // A word that names a side gives that side's button; a word that names no side gives both.
            const std::string af_button = !with_condition ? std::string("［左AF］または［右AF］")
                : alias == "CAM-A" ? std::string("［左AF］") : std::string("［右AF］");
            Require(text::AfButtonDraft(camera) == af_button, "the focus button named for a camera word changed");
            const auto saved = text::DescribeOneCameraResult(Reason::Saved, camera);
            Require(saved.has_value() && saved->size() == 2U, "a saved one-camera result has two rows");
            CheckDisplayRow((*saved)[0], "result", camera + "だけを撮影して、原画像を保存しました");
            CheckDisplayRow((*saved)[1], text::kNoCompositeRowKind,
                "合成なし　1 台だけ撮ったので、つないだ画像は作っていません");
            Require((*saved)[1].text.find("出力できません") == std::string::npos,
                "the no-composite row of a one-camera result says that the photograph cannot be output");
            const auto failed = text::DescribeOneCameraResult(Reason::NoPhotograph, camera);
            Require(failed.has_value() && failed->size() == 1U, "a failed one-camera result has one row");
            // #466 (a draft that replaces an approved sentence): the cause is not known, so the checks come in the order they are likely to help.
            CheckDisplayRow((*failed)[0], "result", camera + "の撮影ができませんでした。原因は分かっていません。次の順に確かめてから、" + std::string(press) +
                "。①" + camera + "の電源と USB ②" + af_button + "でピントを合わせる");
            // The two reasons the core can state (#466, drafts): each names what the camera answered and the checks in order.
            const auto out_of_focus = text::DescribeOneCameraResult(Reason::NoPhotographOutOfFocus, camera);
            Require(out_of_focus.has_value() && out_of_focus->size() == 1U, "an out-of-focus one-camera result has one row");
            CheckDisplayRow((*out_of_focus)[0], "result", camera + "はピントが合わず、シャッターが切れませんでした。" + af_button +
                "でピントを合わせてから、" + std::string(press));
            const auto no_notice = text::DescribeOneCameraResult(Reason::NoPhotographNoNotice, camera);
            Require(no_notice.has_value() && no_notice->size() == 1U, "a no-notice one-camera result has one row");
            CheckDisplayRow((*no_notice)[0], "result", camera + "から写真が届きませんでした。①" + af_button + "でピントを合わせる ②" + camera +
                "の電源と USB を確かめる の順に確かめてから、" + std::string(press));
            // The body sentence of a pair capture ends with the press of ［撮影］ and, with that press changed, is the sentence of one camera.
            {
                std::vector<text::Row> pair_form{
                    {"result", text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::OutOfFocus, camera)},
                    {"result", text::DescribeNoPhotographBodyDraft(text::NoPhotographReason::NoPhotographNotice, camera)}};
                for (const auto& row : pair_form) Require(row.text.ends_with(text::kPressCaptureDraft), "a body sentence of a pair capture lost its press");
                text::AdaptRowsToOneCameraShotDraft(pair_form);
                Require(pair_form[0].text == (*out_of_focus)[0].text && pair_form[1].text == (*no_notice)[0].text,
                    "the body sentence of a pair capture, with the press of one camera, is the sentence of a one-camera capture");
            }
            // #466 (H1, a draft): a silent failure that repeated keeps the mark, so the sentence gives the steps of the hold for that camera.
            const auto repeated = text::DescribeOneCameraResult(Reason::NoPhotographRepeated, camera);
            Require(repeated.has_value() && repeated->size() == 1U, "a repeated silent failure of one camera has one row");
            CheckDisplayRow((*repeated)[0], "result", camera + "から写真が届かない撮影が続きました。写真が出来ているか確かめられないので、" + camera +
                "の電源を切って入れ直し、準備の画面で止めを解いてから、" + std::string(press));
            {
                std::vector<text::Row> pair_form{{"result", text::DescribeQuietHoldBodyDraft(text::QuietHoldReason::RepeatedSilentFailure, camera)}};
                Require(pair_form[0].text.ends_with(text::kPressCaptureDraft), "the kept-mark sentence of a pair capture lost its press");
                text::AdaptRowsToOneCameraShotDraft(pair_form);
                Require(pair_form[0].text == (*repeated)[0].text,
                    "the kept-mark sentence of a pair capture, with the press of one camera, is the sentence of a one-camera capture");
            }
            const auto uncertain = text::DescribeOneCameraResult(Reason::CaptureUncertain, camera);
            Require(uncertain.has_value() && uncertain->size() == 1U, "an uncertain one-camera result has one row");
            CheckDisplayRow((*uncertain)[0], "result", camera + "の撮影が終わったか確かめられませんでした。カメラの電源を切って入れ直してから、" + std::string(press) +
                "。止めの表示が出ている時は、その手順を先に行ってください");
            // No sentence of a capture of one camera tells a person to press ［撮影］, and every sentence of a failure names the button of that
            // camera. The sentences stay inside the 512 bytes of a displayed sentence of the pipe.
            for (const auto* rows : {&*failed, &*out_of_focus, &*no_notice, &*repeated, &*uncertain}) {
                for (const auto& row : *rows) {
                    Require(row.text.find("［撮影］") == std::string::npos && row.text.find(text::kPressCaptureDraft) == std::string::npos &&
                            row.text.find(press) != std::string::npos && row.text.size() <= kWpdAgentMaxTextBytes && IsWpdAgentV3DisplayText(row.text),
                        "a sentence of a failed capture of one camera names the capture button, omits the button of that camera or is too long");
                }
            }
            for (const auto& row : *saved) Require(row.text.find("［撮影］") == std::string::npos, "a saved capture of one camera names the capture button");
            // The word that says which camera, and only the saved result says "no composite".
            for (const auto* rows : {&*saved, &*failed, &*uncertain}) {
                Require((*rows)[0].text.find(camera) != std::string::npos, "a one-camera result row omitted the camera word");
            }
            Require(failed->front().text.find("合成なし") == std::string::npos &&
                    uncertain->front().text.find("合成なし") == std::string::npos,
                "a result with no photograph says no composite");
        }
    }

    // A word that names an alias, is empty or breaks the text rules gives no sentence: the alias is for the structured field.
    for (const std::string_view bad : {std::string_view{}, std::string_view{"CAM-A のカメラ"}, std::string_view{"cam-b のカメラ"},
             std::string_view{"左側の\nカメラ"}}) {
        for (const auto reason : {Reason::Saved, Reason::NoPhotograph, Reason::CaptureUncertain, Reason::NoPhotographOutOfFocus,
                 Reason::NoPhotographNoNotice, Reason::NoPhotographRepeated}) {
            Require(!text::DescribeOneCameraResult(reason, bad).has_value(), "a one-camera result accepted an invalid camera word");
        }
    }

    // A word that the text rules of the capture stage take, but that makes a row the rules of a displayed sentence of the pipe refuse,
    // gives no sentence either. The first gate does not see these: the word alone is fine.
    const auto repeated_kana = [](std::size_t count) {
        std::string word;
        for (std::size_t i = 0; i < count; ++i) word += "カ";  // three bytes
        return word;
    };
    // A time with one digit before the colon: the rule of the pipe refuses it and the rule of the capture stage does not.
    const std::string one_digit_time = "9:30のカメラ";
    Require(IsWpdAgentV2NonEmptyText(one_digit_time) && !IsWpdAgentV3DisplayText(one_digit_time),
        "the word with a one-digit time no longer shows the gap between the two rules");
    // A word over 512 bytes: no row can hold it.
    const std::string over_limit = repeated_kana(171);
    Require(over_limit.size() == 513U, "the long word is not 513 bytes");
    // A word under 512 bytes that is fine alone, whose row passes 512 bytes (about 480 bytes: every reason adds more than 32).
    const std::string long_word = repeated_kana(160);
    Require(IsWpdAgentV2NonEmptyText(long_word) && long_word.size() == 480U, "the long word is not a text of 480 bytes");
    // How many times the word of the camera stands in the first row of each reason (#466: the sentence of an unknown cause, of a photograph
    // that did not arrive and of a mark that is kept name the camera twice, once for the failure and once for the check or the power
    // steps). A change of the wording that adds or removes a place changes this number, and the slope check below says so. The edge is
    // read from the sentence that is shown, with the press of the button of one camera (48 bytes longer than the press of ［撮影］) in it.
    const auto word_places = [](Reason reason) -> std::size_t {
        return reason == Reason::NoPhotograph || reason == Reason::NoPhotographNoNotice || reason == Reason::NoPhotographRepeated ? 2U : 1U;
    };
    for (const auto reason : {Reason::Saved, Reason::NoPhotograph, Reason::CaptureUncertain, Reason::NoPhotographOutOfFocus,
             Reason::NoPhotographNoNotice, Reason::NoPhotographRepeated}) {
        Require(!text::DescribeOneCameraResult(reason, one_digit_time).has_value(),
            "a one-camera result accepted a word with a one-digit time");
        Require(!text::DescribeOneCameraResult(reason, over_limit).has_value(), "a one-camera result accepted a word over 512 bytes");
        Require(!text::DescribeOneCameraResult(reason, long_word).has_value(),
            "a one-camera result accepted a word whose row passes 512 bytes");
        // The edge of the row: the longest run of characters whose row still fits is a result, and one more character is not. The word
        // stands `places` times in the row and the focus button the row names depends on the first character of the word (a word that
        // starts with 左 or 右 names that side's button, any other word names both), so the edge is found for each kind of first character:
        // a word of kana only, and a word that starts with 左. The bytes of the sentence around the words are read from the result of a
        // word of one kana after the prefix.
        const std::size_t places = word_places(reason);
        for (const std::string_view prefix : {std::string_view{}, std::string_view{"左"}}) {
            const auto word_of = [&](std::size_t count) { return std::string(prefix) + repeated_kana(count); };
            const auto probe = text::DescribeOneCameraResult(reason, word_of(1));
            const auto probe_two = text::DescribeOneCameraResult(reason, word_of(2));
            Require(probe.has_value() && !probe->empty() && probe_two.has_value() && !probe_two->empty(),
                "a short camera word gave no sentence");
            // Every added kana adds three bytes at each place of the word: the number of places is read from the sentence and must be the
            // number written above.
            Require(probe_two->front().text.size() == probe->front().text.size() + 3U * places,
                "the number of places of the camera word in the first row changed");
            Require(text::AfButtonDraft(word_of(1)) == text::AfButtonDraft(word_of(40)),
                "the focus button named for a word changes with the length of the word");
            const std::size_t around = probe->front().text.size() - 3U * places;
            const std::size_t fits = (kWpdAgentMaxTextBytes - around) / (3U * places);
            const auto at_edge = text::DescribeOneCameraResult(reason, word_of(fits));
            Require(at_edge.has_value() && at_edge->front().text.size() <= kWpdAgentMaxTextBytes &&
                    at_edge->front().text.size() + 3U * places > kWpdAgentMaxTextBytes,
                "the longest word whose row fits 512 bytes gave no sentence");
            Require(IsWpdAgentV2NonEmptyText(word_of(fits + 1U)), "the word one character over the edge is still a word the first gate takes");
            Require(!text::DescribeOneCameraResult(reason, word_of(fits + 1U)).has_value(),
                "a one-camera result accepted a word whose row passes 512 bytes by one character");
        }
    }

    // The reasons that both captures say go through DescribeResult. None of them says that the two photographs or the composite are
    // missing or made, so one-camera captures use them as they are.
    using Pair = text::ResultReason;
    for (const auto reason : {Pair::Deadline, Pair::SettingsMismatch, Pair::RegistrationOrWriteHold, Pair::RecordingDestination,
             Pair::StoppedBeforeCapture, Pair::HoldNotice}) {
        const auto rows = text::DescribeResult(reason);
        Require(!rows.empty(), "a shared reason has no sentence");
        for (const auto& row : rows) {
            Require(IsWpdAgentV3DisplayText(row.text), "a shared reason is not a displayed sentence of the pipe");
            Require(row.text.find("つないだ") == std::string::npos && row.text.find("両方") == std::string::npos &&
                    row.text.find("合成") == std::string::npos,
                "a shared reason says something that is wrong for one camera");
        }
    }

    // The buttons: the alias is in the text, so it is a sentence that may name an alias and is not a displayed sentence.
    for (const auto& [alias, expected] : {std::pair<std::string_view, std::string_view>{"CAM-A", "CAM-A だけ撮影・保存"},
             std::pair<std::string_view, std::string_view>{"CAM-B", "CAM-B だけ撮影・保存"}}) {
        const auto button = text::DescribeOneCameraButton(alias);
        Require(button == expected, "one-camera button text differs from the expected text");
        Require(IsValidWpdAgentText(button) && IsWpdAgentV3Text(button) && !IsWpdAgentV3DisplayText(button),
            "one-camera button text breaks the rules of a text that may name an alias");
        ++checked_texts;
    }
    for (const std::string_view alias : {"", "A", "CAM-AA", "CAM-", "cam-a ", "CAM-A\n"}) {
        Require(text::DescribeOneCameraButton(alias).empty(), "one-camera button accepted an invalid alias");
    }
}

// #458: the sentences of a refused check before a capture. One map from the kind to the sentence, shared by the development window
// (still_pair_text.hpp, whose own test is still_pair_contracts) and the camera agent's result rows. The expected sentences are written out
// here: they are the ones the development window has always said, and a change of one of them changes both screens.
// #466 (drafts): a body whose shutter was acknowledged, whose photograph did not arrive, and for which no fact of the capture names why a mark
// remains. The sentences are pinned as they are written; they say "did not arrive", never that no photograph exists, and they give the steps
// of the hold once, in one direction, ending with the press that the adapters of a calibration shot and of one camera change.
void CheckNoOriginalText() {
    constexpr std::string_view press = "もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください";
    using Reason = text::OneCameraResult;
    for (const std::string_view camera : {std::string_view{"左のカメラ"}, std::string_view{"右のカメラ"}, std::string_view{"左側のカメラ"},
             std::string_view{"1 台目のカメラ"}}) {
        const std::string word(camera);
        const auto silent = text::DescribeNoOriginalBodyDraft(false, camera);
        const auto focus = text::DescribeNoOriginalBodyDraft(true, camera);
        Require(silent == word + "：シャッターは受け付けましたが、写真が届きませんでした。", "the sentence of a body that answered nothing changed");
        Require(focus == word + "：ピントが合っていないとカメラが答え、写真が届きませんでした。", "the sentence of a body that answered out of focus changed");
        const auto af = text::AfButtonDraft(camera);
        const auto steps = text::DescribeNoOriginalStepsDraft(camera, af);
        Require(steps == "カメラの中に写真が残っているかもしれないので、このまま撮影はできません。" + word +
                "の電源を切って入れ直し、準備の画面で止めを解いてから、" + af + "でピントを合わせて、もう一度［撮影］を押してください",
            "the steps of a hold that no fact names changed");
        Require(steps.ends_with(text::kPressCaptureDraft), "the steps lost the press that the adapters change");
        for (const auto* sentence : {&silent, &focus, &steps}) {
            Require(sentence->find("原因は分かっていません") == std::string::npos && sentence->find("最後まで読めません") == std::string::npos &&
                    sentence->find("写真がありません") == std::string::npos && sentence->find("写真が無い") == std::string::npos &&
                    sentence->size() <= kWpdAgentMaxTextBytes && IsWpdAgentV3DisplayText(*sentence),
                "a sentence of a hold that no fact names says a cause it does not know, says no photograph exists, or is not a displayed sentence");
        }
        // The press is changed for a calibration shot and for one camera.
        for (const auto& [adapt, replacement] : {std::pair{0, text::kPressCaptureInCalibrationDraft}, std::pair{1, text::kPressCaptureOneCameraDraft}}) {
            std::vector<text::Row> rows{{"reason", steps}};
            if (adapt == 0) text::AdaptRowsToCalibrationShotDraft(rows);
            else text::AdaptRowsToOneCameraShotDraft(rows);
            Require(rows[0].text.ends_with(replacement) && rows[0].text.find("［撮影］") == std::string::npos, "an adapter did not change the press of the steps");
        }
        // A capture of one camera: the sentence of that camera, then the steps with the button of that camera.
        for (const auto reason : {Reason::NoOriginalUnexplained, Reason::NoOriginalFocusAnswered}) {
            const auto rows = text::DescribeOneCameraResult(reason, camera);
            Require(rows.has_value() && rows->size() == 2U, "a one-camera result of a hold that no fact names has two rows");
            CheckDisplayRow((*rows)[0], "result", reason == Reason::NoOriginalFocusAnswered ? focus : silent);
            CheckDisplayRow((*rows)[1], "reason", "カメラの中に写真が残っているかもしれないので、このまま撮影はできません。" + word +
                "の電源を切って入れ直し、準備の画面で止めを解いてから、" + af + "でピントを合わせて、" + std::string(press));
            for (const auto& row : *rows) Require(row.text.find("［撮影］") == std::string::npos, "a one-camera row names the capture button");
        }
    }
    // The button of a pair is the one that focuses both bodies.
    Require(text::kBothAfButtonDraft == "［両方AF］", "the button that focuses both bodies changed");
    // A word that names an alias, is empty or breaks the text rules gives no sentence of a capture of one camera.
    for (const std::string_view bad : {std::string_view{}, std::string_view{"CAM-A のカメラ"}, std::string_view{"9:30のカメラ"}}) {
        for (const auto reason : {Reason::NoOriginalUnexplained, Reason::NoOriginalFocusAnswered})
            Require(!text::DescribeOneCameraResult(reason, bad).has_value(), "a one-camera result accepted an invalid camera word");
    }
}

void CheckPreflightRefusalText() {
    namespace pre = a0::phase0::experimental::still_preflight_text;
    using a0::phase0::experimental::StillPreflightKind;
    using a0::phase0::experimental::VerifiedStillPreflight;
    const auto status = [](StillPreflightKind kind, std::optional<std::uint16_t> code = std::nullopt) {
        VerifiedStillPreflight value;
        value.kind = kind;
        value.event_code = code;
        return value;
    };
    // `action` (#466, a draft): what a person does next, which the camera agent's row says after the sentence. The development window's
    // sentence is unchanged. The focus action names the left body's button; the loop below turns it for the right body.
    struct Case {
        VerifiedStillPreflight status;
        std::string_view sentence;
        std::string_view action;
    };
    constexpr std::string_view retry_or_power = "もう一度［撮影］を押してください。続く時は、カメラの電源を入れ直してください";
    const std::vector<Case> cases{
        {status(StillPreflightKind::Event, 0xc102), "前の撮影の『撮影終了』の知らせが本体に残っていました（0xC102）。", retry_or_power},
        {status(StillPreflightKind::Event, 0x400d), "前の撮影の『撮影終了』の知らせが本体に残っていました（0x400D）。", retry_or_power},
        {status(StillPreflightKind::Event, 0x4005),
            "本体から『記録先が外れた』という知らせが届いていました（0x4005）。USB の抜き差し後に出ることがあります。", retry_or_power},
        {status(StillPreflightKind::Event, 0xc101), "PC に取り込んでいない画像が本体にある、という知らせがありました（0xC101）。",
            "カメラの電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Event, 0x4002), "想定していない知らせがありました（0x4002）。",
            "カメラの電源を切って入れ直し、準備の画面で止めを解いてから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Event, 0x4fff), "想定していない知らせがありました（0x4FFF）。", retry_or_power},
        {status(StillPreflightKind::Event), "想定していない知らせがありました。", retry_or_power},
        {status(StillPreflightKind::NotSettled), "本体の状態が続けて変わったので止めました。",
            "カメラ本体のボタンやダイヤルに触れずに少し待ってから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Quality), "画質が JPEG Fine になっていません。",
            "カメラ本体で画質を JPEG Fine にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません"},
        {status(StillPreflightKind::Size), "画像サイズが L になっていません。",
            "カメラ本体で画像サイズを L にしてから、もう一度［撮影］を押してください。このアプリはカメラの設定を変えません"},
        {status(StillPreflightKind::LiveViewOn), "ライブビューが止まり切っていませんでした。",
            "カメラ本体でライブビューが入っていないか確かめ、入っていれば止めてから、もう一度［撮影］を押してください"},
        // #426: the check of a capture that is taken on the Live session that stays open found the body's Live View off.
        {status(StillPreflightKind::LiveViewOff), "カメラのライブビューが止まっていたため、撮影しませんでした。",
            "［撮り直す］で映像に戻してから、もう一度［撮影］を押してください。"},
        {status(StillPreflightKind::NotReady), "本体が 10 秒たっても準備中のままでした。",
            "カメラ本体の処理が終わるのを待ってから、もう一度［撮影］を押してください。続く時は、カメラの電源を入れ直してください"},
        {status(StillPreflightKind::OutOfFocus), "ピントが合っていないと本体が答えました。",
            "［左AF］でピントを合わせてから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Identity), "登録済みのカメラとして確かめられませんでした。",
            "カメラの USB をつなぎ直し、ライブを止めて、ライブを始め直してから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Transport), "本体と通信できませんでした。",
            "カメラの USB と電源を確かめてから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::Close), "点検の後の接続の終了を確かめられませんでした。",
            "カメラの電源を切って入れ直してから、もう一度［撮影］を押してください"},
        {status(StillPreflightKind::DeadlineStop), "制限時間または停止の要求で点検を終えられませんでした。",
            "もう一度［撮影］を押してください"},
        {status(StillPreflightKind::None), "点検を終えられませんでした。",
            "もう一度［撮影］を押してください。続く時は、カメラの USB と電源を確かめてください"},
    };
    for (const auto& item : cases) {
        Require(pre::RefusalSentence(item.status) == item.sentence, "a refusal sentence differs from the one the development window says");
        ++checked_texts;
    }
    Require(pre::RefusalSentence(status(StillPreflightKind::RecordingMedia)).empty(),
        "the recording destination has no shared sentence: each screen says it its own way");
    // #426: the two parts of the refusal `live_view_off` are, together, the one sentence that was agreed for it, byte for byte; the part
    // that says what to do holds the one press of kPressCaptureDraft (so the rows of a calibration shot and of a capture of one camera
    // can turn it, checked for every row below); and it is not the sentence of Live View found on, which is today's refusal.
    {
        const auto off = status(StillPreflightKind::LiveViewOff);
        const auto whole = pre::RefusalSentence(off) + pre::RefusalActionDraft(off, pre::kBodyWords[0]);
        Require(whole == "カメラのライブビューが止まっていたため、撮影しませんでした。［撮り直す］で映像に戻してから、もう一度［撮影］を押してください。",
            "the sentence of a capture refused because Live View was off changed");
        Require(whole == std::string(text::kLiveViewOffSentenceDraft) + std::string(text::kLiveViewOffActionDraft),
            "the refusal of Live View off is not made of its two shared parts");
        {
            // #426: the calibration screen has no ［撮り直す］. The calibration form of this refusal names the button that starts Live View.
            std::vector<text::Row> in_calibration{{"result", whole}};
            text::AdaptRowsToCalibrationShotDraft(in_calibration);
            Require(in_calibration[0].text ==
                    "カメラのライブビューが止まっていたため、撮影しませんでした。「ライブを始める」で映像に戻してから、校正の画面に戻って、もう一度撮影してください。",
                "the calibration form of the refusal of a lent session with Live View off changed");
            Require(text::kLiveViewOffActionDraft.find(text::kRetakeBackToLiveDraft) != std::string_view::npos &&
                    in_calibration[0].text.find("［撮り直す］") == std::string::npos && IsWpdAgentV3DisplayText(in_calibration[0].text) &&
                    in_calibration[0].text.size() <= kWpdAgentMaxTextBytes,
                "the calibration form of the refusal names a button that the calibration screen does not have, or is not a displayed sentence");
        }
        Require(text::kLiveViewOffActionDraft.find(text::kPressCaptureDraft) != std::string_view::npos,
            "the refusal of Live View off does not name the capture button by the shared press");
        Require(pre::RefusalActionDraft(off, pre::kBodyWords[0]) == pre::RefusalActionDraft(off, pre::kBodyWords[1]),
            "the refusal of Live View off names a side");
        Require(pre::RefusalSentence(off) != pre::RefusalSentence(status(StillPreflightKind::LiveViewOn)) && pre::HasRowOfItsOwn(off),
            "the refusal of Live View off has no sentence or row of its own");
        ++checked_texts;
    }

    // The rows of the camera agent: one row per refused body, in the order of the bodies, naming the body by its place and never by its alias.
    // Every sentence of the table, for either body, passes the pipe's rule for a displayed sentence and the C# reader's limits (512 bytes, no
    // alias, no "N:M", no backslash, no "//").
    const auto row_ok = [](const pre::RefusalRow& row) {
        return IsWpdAgentV3DisplayText(row.text) && row.text.size() <= kWpdAgentMaxTextBytes && !WpdAgentV2TextMentionsCameraAlias(row.text) &&
            row.text.find('\\') == std::string::npos && row.text.find("//") == std::string::npos &&
            !std::regex_search(row.text, std::regex(R"(\d{1,2}:\d{2})")) &&
            !row.kind.empty() && row.kind.size() <= 32 && std::ranges::all_of(row.kind, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); });
    };
    for (const auto& item : cases) {
        for (std::size_t body = 0; body < 2; ++body) {
            std::array<const VerifiedStillPreflight*, 2> refused{};
            refused[body] = &item.status;
            const auto rows = pre::AgentRefusalRows(refused);
            if (!pre::HasRowOfItsOwn(item.status)) {
                // The refusal with no kind has a sentence for the development window and no row of its own in the camera agent's result.
                Require(rows.empty(), "a refusal without a row of its own gives no row");
                continue;
            }
            Require(rows.size() == 1, "one refused body gives one row");
            Require(row_ok(rows.front()), "a row of a refused body is refused by the pipe's rules");
            Require(rows.front().kind == (body == 0 ? "refusalLeft" : "refusalRight"), "the row kind names the place of the body");
            std::string action(item.action);
            if (body == 1 && item.status.kind == StillPreflightKind::OutOfFocus) {
                const std::string left_button = "［左AF］";
                action.replace(action.find(left_button), left_button.size(), "［右AF］");
            }
            Require(rows.front().text == std::string(body == 0 ? "左のカメラ：" : "右のカメラ：") + std::string(item.sentence) + action,
                "the row is the word for the body, the shared sentence, then what to do next");
            Require(rows.front().text.find("［撮影］") != std::string::npos && !action.empty(),
                "a refusal row says what to do next, not only what happened");
            // #466: every row that names the capture button names it with the one press of kPressCaptureDraft, so that a calibration shot and a
            // capture of one camera (which cannot press ［撮影］) can change it: no ［撮影］ is left in either form, each says the button
            // of its own screen, and the row is still a displayed sentence of the pipe inside 512 bytes.
            {
                std::vector<text::Row> calibration{{"result", rows.front().text}};
                std::vector<text::Row> one_camera{{"result", rows.front().text}};
                text::AdaptRowsToCalibrationShotDraft(calibration);
                text::AdaptRowsToOneCameraShotDraft(one_camera);
                Require(calibration[0].text.find("［撮影］") == std::string::npos &&
                        calibration[0].text.find("校正の画面に戻って、もう一度撮影してください") != std::string::npos &&
                        IsWpdAgentV3DisplayText(calibration[0].text) && calibration[0].text.size() <= kWpdAgentMaxTextBytes,
                    "a refusal row of a calibration shot names the capture button or is not a displayed sentence");
                Require(one_camera[0].text.find("［撮影］") == std::string::npos &&
                        one_camera[0].text.find("もう一度、同じカメラの［だけ撮影・保存］のボタンを押してください") != std::string::npos &&
                        IsWpdAgentV3DisplayText(one_camera[0].text) && one_camera[0].text.size() <= kWpdAgentMaxTextBytes,
                    "a refusal row of a capture of one camera names the capture button or is not a displayed sentence");
            }
            ++checked_texts;
        }
    }
    {
        // Both bodies refused: two rows, the left one first; neither refused: none.
        const auto left = status(StillPreflightKind::Quality);
        const auto right = status(StillPreflightKind::OutOfFocus);
        const auto both = pre::AgentRefusalRows({&left, &right});
        Require(both.size() == 2 && both[0].kind == "refusalLeft" && both[1].kind == "refusalRight" && both[0].kind != both[1].kind,
            "two refused bodies give two rows with two kinds");
        Require(both.size() == 2 && both[0].text.find("画質が") != std::string::npos && both[1].text.find("ピント") != std::string::npos,
            "each row says what its own body answered");
        Require(pre::AgentRefusalRows({nullptr, nullptr}).empty(), "no refused body, no row");
        // A refusal that has no row of its own gives none: the kind-less one is a settings refusal (its rows say it) and the recording
        // destination has its own row in the result.
        const auto none = status(StillPreflightKind::None);
        const auto media = status(StillPreflightKind::RecordingMedia);
        Require(pre::AgentRefusalRows({&none, &media}).empty(), "a refusal without a row of its own gives no row");
        Require(pre::AgentRefusalRows({&media, &right}).size() == 1 && pre::AgentRefusalRows({&media, &right}).front().kind == "refusalRight",
            "the other body still gets its row when one body's refusal has none");
        // The two words of a body are not aliases (the row count of a whole result is checked by the camera agent's capture test).
        for (const auto word : pre::kBodyWords) Require(!WpdAgentV2TextMentionsCameraAlias(word) && IsWpdAgentV2NonEmptyText(word), "a body word is not allowed");
    }
}

// #458: the approval of the settings is a warning, not a stop. The sentences that say so are pinned here: the row of a pair capture taken
// with settings that were not approved, the notice of settings not yet approved, and the question of the approval. The sentence of a
// capture that stopped for a settings write starts with the first sentence of the press refused for the same reason and then says what
// to do next (#466; until then it was that sentence byte for byte).
void CheckSettingsApprovalText() {
    const auto plain_display = [](std::string_view sentence) {
        Require(IsWpdAgentV3DisplayText(std::string(sentence)), "a sentence of the approval is not a displayed sentence of the pipe");
        Require(sentence.size() <= kWpdAgentMaxTextBytes, "a sentence of the approval passes 512 bytes");
        Require(!WpdAgentV2TextMentionsCameraAlias(sentence) && sentence.find("CAM-") == std::string_view::npos,
            "a sentence of the approval names a camera");
        Require(sentence.find('\\') == std::string_view::npos && sentence.find("//") == std::string_view::npos,
            "a sentence of the approval holds a path");
    };

    Require(text::kSettingsUnapprovedRowKind == "settingsUnapproved", "the kind of the row of unapproved settings changed");
    const auto unapproved = text::DescribeSettingsUnapproved();
    CheckDisplayRow(unapproved, "settingsUnapproved",
        "警告　承認していない撮影の設定で撮りました。設置・校正の画面で設定を確かめ、よければ『この設定で承認』を押してください");
    plain_display(unapproved.text);
    for (const auto kind : {text::kNoCompositeRowKind, text::kLiveHeldRowKind, text::kLiveStoppedRowKind}) {
        Require(text::kSettingsUnapprovedRowKind != kind, "the row of unapproved settings has the kind of another row");
    }

    const auto not_approved = text::DescribeSettings(text::SettingsStatus::NotApproved, text::SettingsSummary{100, 1, 125, 800});
    Require(not_approved.has_value() && !not_approved->rows.empty(), "settings not approved gave no text");
    Require(not_approved->rows.back().kind == "settingsNotice", "the last row of settings not approved is not its notice");
    CheckText(not_approved->rows.back().text,
        "この設定はまだ承認されていません。撮影はできますが、結果に警告が出ます。よければ『この設定で承認』を押してください。");
    plain_display(not_approved->rows.back().text);
    CheckText(not_approved->confirm.text, "読んだ撮影の設定を承認しますか。承認した後に設定が変わった時は、撮影の結果に警告が出ます。");
    plain_display(not_approved->confirm.text);
    // The question of the approval is the same for every status that has the press.
    const auto approved = text::DescribeSettings(text::SettingsStatus::Approved, text::SettingsSummary{100, 1, 125, 800});
    Require(approved.has_value() && approved->confirm.text == not_approved->confirm.text, "the question of the approval differs by status");
    // Neither sentence says that the capture is stopped or needs the approval.
    for (const auto& sentence : {not_approved->rows.back().text, not_approved->confirm.text, unapproved.text}) {
        Require(sentence.find("撮影できません") == std::string::npos && sentence.find("承認が要ります") == std::string::npos,
            "a sentence of the approval says that the capture needs it");
    }

    const auto write_hold = text::DescribeResult(text::ResultReason::RegistrationOrWriteHold);
    Require(write_hold.size() == 2U && write_hold[1].kind == "settings", "the result of a settings write hold has two rows");
    // #466: the result row says what happened in the words of the refused press, then what to do next. The press refusal itself is
    // shared with presses other than the capture (a swap, a recalibration), so it keeps its own ending.
    {
        const auto refusal = PressRefusalText("settingsWriteHold");
        const auto first_end = refusal.find("。");
        Require(first_end != std::string_view::npos, "the refusal of a settings write hold has no first sentence");
        const auto first = refusal.substr(0, first_end + std::string_view("。").size());
        Require(std::string_view(write_hold[1].text).starts_with(first),
            "the result of a settings write hold does not start with the first sentence of the refused press");
        Require(write_hold[1].text.find("［撮影］") != std::string::npos, "the result of a settings write hold does not say what to do next");
    }
    CheckText(write_hold[0].text, text::DescribeResult(text::ResultReason::SettingsMismatch).at(0).text);
    for (const auto& row : write_hold) {
        Require(row.text.find("承認") == std::string::npos, "the result of a settings write hold speaks of the approval");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        Require(argc == 2, "fixture directory argument is required");
        const fs::path root(argv[1]);
        CheckPressRefusals(root);
        CheckCombinedRecoveryText();
        CheckPowerCycleOnlyText();
        CheckAdditionalText();
        CheckOneCameraText();
        CheckNoOriginalText();
        CheckLiveHeldRow();
        CheckLiveStoppedRow();
        CheckLiveStateRows();
        CheckLiveOpenCaptureText();
        CheckCaptureRoomText();
        CheckPreflightRefusalText();
        CheckSettingsApprovalText();
        std::size_t state_fixtures = 0;
        for (const auto& file : fs::directory_iterator(root)) {
            const auto name = file.path().filename().string();
            if (!name.starts_with("state-") || !name.ends_with(".response.json")) continue;
            try {
                const auto response = ReadFixture(file.path());
                const auto& state = Field(response, "payload");
                CheckHolds(state);
                CheckSettings(state);
                CheckPresses(state);
                CheckFocus(state, name);
                CheckCapture(state);
            } catch (const std::exception& error) {
                throw std::runtime_error(name + ": " + error.what());
            }
            ++state_fixtures;
        }
        Require(state_fixtures > 0, "no states in fixture set");
        // Every listed fixture exists and is still undecided: three actions of two cameras each.
        Require(undecided_focus_actions == kUndecidedLiveFocusRows.size() * 6U, "an undecided focus fixture is missing");
        std::cout << "Verified " << checked_texts << " display fields in " << state_fixtures << " state fixtures; not compared here: "
                  << stage2_presses << " press rows of the stage 2 session, " << undecided_focus_actions
                  << " focus actions of live fixtures that the state does not decide\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "Capture stage text: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
