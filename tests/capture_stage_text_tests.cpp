#include "a0/phase0/experimental/capture_stage_text.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace text = a0::phase0::experimental::capture_stage_text;
namespace fs = std::filesystem;
using a0::common::protocol_json::BasicJsonParser;
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
using a0::phase0::experimental::IsValidWpdAgentText;
using a0::phase0::experimental::IsWpdAgentV2NonEmptyText;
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
    Require(actual == expected, "display text bytes differ from the expected text");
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
        const auto actual = text::DescribeHold(kind, cause, alias);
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

std::string_view CaptureRefusalReason(const JsonValue& capture) {
    const auto& allowed = Field(capture, "allowed");
    if (Field(allowed, "allowed").boolean) return {};
    const auto code = StringField(allowed, "code");
    using Reason = text::StateReason;
    if (code == "liveNotRunning") return text::DescribeStateReason(Reason::LiveRequiredForCapture);
    if (code == "captureRunning") return text::DescribeStateReason(Reason::CaptureRunning);
    if (code == "cameraHold") return text::DescribeStateReason(Reason::CameraHeld);
    if (code == "holdRecordUnreadable") return text::DescribeStateReason(Reason::HoldRecordUnreadable);
    throw std::runtime_error("unknown capture refusal code in fixture");
}

void CheckPresses(const JsonValue& state) {
    const auto& capture = Field(state, "capture");
    const auto status = StringField(capture, "status");
    const auto settings = StringField(Field(state, "settings"), "status");
    const auto& cameras = Field(state, "cameras").array;
    bool live = false;
    for (const auto& camera : cameras) live = live || StringField(camera, "state") == "live";
    for (const auto& press : Field(state, "presses").array) {
        const auto name = StringField(press, "press");
        const auto expected = StringField(press, "reason");
        if (Field(press, "allowed").boolean) {
            CheckText({}, expected);
            continue;
        }
        if (name == "CapturePair") {
            CheckText(CaptureRefusalReason(capture), expected);
            continue;
        }
        if (name == "AutoFocus" || name == "FocusNear" || name == "FocusFar") {
            // The session writes a refused focus press with the text of its code: captureRunning during a capture,
            // focusUnavailable when no camera offers the action.
            CheckText(PressRefusalText(CaptureInProgress(status) ? "captureRunning" : "focusUnavailable"), expected);
            continue;
        }
        using Reason = text::StateReason;
        Reason reason;
        if (CaptureInProgress(status) && name != "StopLive") reason = Reason::CaptureRunning;
        else if (name == "StartLive") reason = Reason::LiveRunning;
        else if (name == "StopLive") reason = Reason::LiveStopped;
        else if (name == "StepPosition") reason = Reason::LiveRequiredForStep;
        else if (name == "ReturnToAutomatic") reason = Reason::NoManualPosition;
        else if (name == "ApproveCaptureSettings") {
            if (settings == "mismatch") reason = Reason::SettingsMismatch;
            else if (settings == "approved") reason = Reason::SettingsApproved;
            else reason = Reason::SettingsUnread;
        } else if (name == "ReleaseCameraHold") {
            if (!Field(state, "holdsReadable").boolean) reason = Reason::HoldRecordUnreadable;
            else if (live) reason = Reason::LiveRunning;
            else reason = Reason::HoldNotFound;
        } else throw std::runtime_error("unknown press in fixture");
        CheckText(text::DescribeStateReason(reason), expected);
    }
}

void CheckCapture(const JsonValue& state) {
    const auto& capture = Field(state, "capture");
    const auto status = StringField(capture, "status");
    std::vector<text::Row> progress;
    if (status == "stoppingLive") progress.push_back(text::DescribeProgress(text::Progress::StoppingLive));
    else if (status == "capturing") progress.push_back(text::DescribeProgress(text::Progress::Capturing));
    else if (status == "composing") progress.push_back(text::DescribeProgress(text::Progress::Composing));
    else if (!Field(state, "holdsReadable").boolean) progress.push_back(text::DescribeProgress(text::Progress::HoldRecordUnreadable));
    CheckRows(progress, Field(capture, "rows").array);
    CheckText(CaptureRefusalReason(capture), StringField(Field(capture, "allowed"), "reason"));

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
            Reason::SettingsMismatch : Reason::SettingsNotApproved;
    } else throw std::runtime_error("unknown capture result in fixture");

    auto actual = text::DescribeResult(reason);
    if (kind == "composite" && !Field(state, "holds").array.empty()) {
        auto notice = text::DescribeResult(Reason::HoldNotice);
        actual.push_back(std::move(notice.front()));
    }
    std::vector<JsonValue> expected;
    for (const auto& row : Field(result, "rows").array) {
        const auto row_kind = StringField(row, "kind");
        if (row_kind != "seam" && row_kind != "correction") expected.push_back(row);
    }
    CheckRows(actual, expected);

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
    Require(codes.size() == 16 && refusals.size() == codes.size(), "wrong fixture refusal count");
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

void CheckAdditionalText() {
    using Notice = text::LocalNotice;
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
    CheckText(text::DescribeResult(text::ResultReason::StoppedBeforeCapture).at(0).text,
        "撮影が始まる前に止まりました。シャッターは送っていません");
    CheckText(text::DescribeResult(text::ResultReason::RecordingDestination).at(1).text,
        "カメラ本体の記録先の設定を確かめてください。このアプリはカメラの設定を変えません。");
}

} // namespace

int main(int argc, char** argv) {
    try {
        Require(argc == 2, "fixture directory argument is required");
        const fs::path root(argv[1]);
        CheckPressRefusals(root);
        CheckCombinedRecoveryText();
        CheckAdditionalText();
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
                CheckCapture(state);
            } catch (const std::exception& error) {
                throw std::runtime_error(name + ": " + error.what());
            }
            ++state_fixtures;
        }
        Require(state_fixtures > 0, "no states in fixture set");
        std::cout << "Verified " << checked_texts << " display fields in " << state_fixtures << " state fixtures\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "Capture stage text: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
