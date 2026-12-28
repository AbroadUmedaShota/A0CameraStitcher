#include "a0/phase0/experimental/wpd_camera_agent_v3_press_judge.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_response_reader.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
using Expectation = WpdAgentV3ResponseExpectation;
using Code = WpdAgentV3PressCode;
using Operation = WpdAgentV3Operation;
using Press = WpdAgentV3Press;
using Rejection = WpdAgentV3Rejection;
namespace fs = std::filesystem;

int checks = 0;
int failures = 0;

void Check(bool passed, std::string_view name, std::string_view detail = {}) {
    ++checks;
    if (passed) return;
    ++failures;
    std::cerr << "FAIL " << name;
    if (!detail.empty()) std::cerr << ": " << detail;
    std::cerr << '\n';
}

struct TestJsonPolicy {
    [[noreturn]] static void Fail(std::string code, std::string message) {
        throw std::runtime_error(code + ": " + message);
    }
};

JsonValue Parse(std::string_view text) {
    return a0::common::protocol_json::BasicJsonParser<TestJsonPolicy, 8U * 1024U * 1024U>(text).Parse();
}

std::string Write(const JsonValue& value) {
    return a0::common::protocol_json::SerializeJsonWith<TestJsonPolicy>(value);
}

std::string ReadFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open fixture " + path.filename().string());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string Compact(std::string_view text) {
    std::string result;
    bool in_string = false;
    bool escaped = false;
    for (const char ch : text) {
        if (!in_string && (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')) continue;
        result += ch;
        if (!escaped && ch == '"') in_string = !in_string;
        escaped = in_string && !escaped && ch == '\\';
    }
    return result;
}

std::vector<std::string> Strings(const JsonValue& list) {
    std::vector<std::string> values;
    for (const auto& item : list.array) values.push_back(item.string);
    return values;
}

JsonValue Value(JsonKind kind, std::string text = {}, bool boolean = false) {
    JsonValue value;
    value.kind = kind;
    value.string = std::move(text);
    value.boolean = boolean;
    return value;
}

JsonValue& At(JsonValue& root, std::initializer_list<std::string_view> path) {
    JsonValue* next = &root;
    for (const auto part : path) {
        if (next->kind == JsonKind::array) {
            next = &next->array.at(std::stoull(std::string(part)));
        } else {
            next = &next->object.at(std::string(part));
        }
    }
    return *next;
}

void CheckIndex(const JsonValue& index, const fs::path& fixtures) {
    const auto& fields = index.object;
    Check(fields.at("schemaVersion").string == kWpdAgentV3SchemaVersion, "index schema version");
    Check(fields.at("marker").string == kWpdAgentMarker, "index marker");

    const std::array limits{
        std::pair<std::string_view, std::size_t>{"maxRequestBytes", kWpdAgentMaxRequestBytes},
        std::pair<std::string_view, std::size_t>{"maxResponseBytes", kWpdAgentMaxResponseBytes},
        std::pair<std::string_view, std::size_t>{"maxFrameBytes", kWpdAgentMaxFrameBytes},
        std::pair<std::string_view, std::size_t>{"maxFrameWidth", kWpdAgentMaxFrameDimension},
        std::pair<std::string_view, std::size_t>{"maxFrameHeight", kWpdAgentMaxFrameDimension},
        std::pair<std::string_view, std::size_t>{"maxCompositeFrameBytes", kWpdAgentV2MaxCompositeFrameBytes},
        std::pair<std::string_view, std::size_t>{"maxCompositeFrameWidth", kWpdAgentV2MaxCompositeFrameDimension},
        std::pair<std::string_view, std::size_t>{"maxCompositeFrameHeight", kWpdAgentV2MaxCompositeFrameDimension},
        std::pair<std::string_view, std::size_t>{"maxTextBytes", kWpdAgentMaxTextBytes},
        std::pair<std::string_view, std::size_t>{"maxCompositeRows", kWpdAgentV3MaxRows},
        std::pair<std::string_view, std::size_t>{"maxCameras", kWpdAgentMaxCameras},
        std::pair<std::string_view, std::size_t>{"maxHolds", kWpdAgentV3MaxHolds},
        std::pair<std::string_view, std::size_t>{"maxImages", kWpdAgentV3MaxImages},
        std::pair<std::string_view, std::size_t>{"maxWarnings", kWpdAgentV3MaxWarnings},
        std::pair<std::string_view, std::size_t>{"holdSerialBits", kWpdAgentV3HoldSerialBits},
    };
    for (const auto& [key, limit] : limits) {
        Check(fields.at("limits").object.at(std::string(key)).string == std::to_string(limit), "index limit", key);
    }

    const auto names = [&](const char* field, const auto& expected) {
        const auto actual = Strings(fields.at(field));
        Check(std::ranges::equal(actual, expected), "index names/order", field);
    };
    names("presses", kWpdAgentV3PressNames);
    names("pressNotAllowedCodes", kWpdAgentV3PressCodeNames);
    names("holdKinds", kWpdAgentV3HoldKindNames);
    names("holdCauses", kWpdAgentV3HoldCauseNames);
    names("placementSources", kWpdAgentV3PlacementSourceNames);
    names("captureStatuses", kWpdAgentV3CaptureStatusNames);
    names("resultKinds", kWpdAgentV3ResultKindNames);
    names("cameraSides", kWpdAgentV3CameraSideNames);
    names("choices", kWpdAgentV3ChoiceNames);
    names("warningCodes", kWpdAgentV3WarningCodeNames);
    names("photoCorrectionCodes", kWpdAgentV3PhotoCorrectionNames);
    names("settingsStatuses", kWpdAgentV3SettingsStatusNames);
    names("photoTiltStates", kWpdAgentV3PhotoTiltStateNames);
    names("readerVerdicts", std::array{WpdAgentV3ReaderVerdictName(WpdAgentV3ReaderVerdict::VersionMismatch)});
    std::vector<std::string_view> group_holds;
    for (const auto name : kWpdAgentV3HoldKindNames) {
        if (IsWpdAgentV3GroupHoldKind(WpdAgentV3HoldKindFromName(name).value())) group_holds.push_back(name);
    }
    names("groupHoldKinds", group_holds);

    std::vector<std::string_view> directions;
    for (const auto direction : kWpdAgentV2Directions) directions.push_back(WpdAgentV2DirectionName(direction));
    names("directions", directions);
    std::vector<std::string_view> sizes;
    for (const auto size : kWpdAgentV2StepSizes) sizes.push_back(WpdAgentV2StepSizeName(size));
    names("sizes", sizes);
    Check(fields.at("pressCodes").object.size() == kWpdAgentV3Presses.size(), "index per-press table size");
    for (const auto press : kWpdAgentV3Presses) {
        const std::string name(WpdAgentV3PressName(press));
        const auto known = Strings(fields.at("pressCodes").object.at(name));
        const auto codes = WpdAgentV3PressCodesOf(press);
        Check(known.size() == codes.size(), "index code count", name);
        for (std::size_t i = 0; i < known.size() && i < codes.size(); ++i) {
            Check(known[i] == WpdAgentV3PressCodeName(codes[i]), "index per-press code/order", name);
        }
    }

    const auto listed = Parse(ReadFile(fixtures / fields.at("refusalDetails").string));
    const auto& entries = listed.object.at("refusals").array;
    Check(entries.size() == kWpdAgentV2Rejections.size(), "fixed refusal table size");
    for (std::size_t i = 0; i < entries.size() && i < kWpdAgentV2Rejections.size(); ++i) {
        const auto& code = entries[i].object.at("code").string;
        const auto rejection = WpdAgentV3RejectionFromCode(code);
        Check(code == kWpdAgentV2Rejections[i].code && rejection &&
            WpdAgentV3RejectionDetail(*rejection) == entries[i].object.at("detail").string, "fixed refusal table", code);
    }
}

// Check fixture display strings independently of the codec. Digests, press ids and the
// encoded images are structured fields; camera aliases can be used in hold instructions.
bool FixtureTextIsClean(const JsonValue& value, std::string_view key = {}) {
    if (value.kind == JsonKind::object) {
        return std::ranges::all_of(value.object, [](const auto& field) {
            return FixtureTextIsClean(field.second, field.first);
        });
    }
    if (value.kind == JsonKind::array) {
        return std::ranges::all_of(value.array, [&](const auto& item) {
            return FixtureTextIsClean(item, key);
        });
    }
    if (value.kind != JsonKind::string) return true;
    constexpr std::array<std::string_view, 8> text_keys{
        "text", "accept", "cancel", "action", "position", "reason", "detail", "failureText"};
    if (std::ranges::find(text_keys, key) == text_keys.end()) return true;
    static const std::regex forbidden(
        R"([[:alpha:]]:[\\/]|\\|/users/|desktop-|usb#vid_|serial|[[:xdigit:]]{32,}|[0-9]{4}[-/][0-9]{1,2}[-/][0-9]{1,2}|[0-9]:[0-9]{2}|run-[0-9]+-[0-9]+)",
        std::regex::icase);
    return !std::regex_search(value.string, forbidden);
}

struct SessionFacts {
    bool live{};
    bool manual{};
    bool capturing{};
    bool rebaking{};
    bool settings_write_hold{};
    bool settings_mismatch{};
    bool hold_unreadable{};
    bool hold_move_fails{};
    // No condition is read, or it has no live estimate: AutoAdjust is refused with autoAdjustUnavailable.
    bool no_live_estimate{};
    std::uint32_t placement{};
    std::uint32_t settings{};
    std::vector<std::uint32_t> holds;
};

SessionFacts Facts(std::string_view precondition, std::string_view example) {
    SessionFacts facts;
    facts.live = precondition.starts_with("live") || precondition == "endedLiveBack";
    facts.manual = precondition == "liveManual";
    facts.capturing = precondition == "capturing";
    facts.rebaking = precondition == "liveRebaking";
    facts.settings_write_hold = precondition == "liveSettingsWriteHold";
    facts.settings_mismatch = precondition == "endedSettingsMismatch";
    facts.no_live_estimate = precondition == "liveNoLiveEstimate";
    facts.placement = facts.manual ? 2U : precondition == "liveAutoAdjusted" ? 1U : 0U;
    if (precondition == "liveSettingsPending") facts.settings = 73519U;
    if (facts.settings_mismatch) facts.settings = 90246U;
    if (precondition == "held") facts.holds = {48172U};
    if (precondition == "heldAtStart") facts.holds = {55126U, 40658U};
    facts.hold_unreadable = example == "refuse-capture-record-unreadable";
    if (facts.hold_unreadable) facts.holds.clear();
    facts.hold_move_fails = example == "refuse-release-move-failed";
    return facts;
}

// The fixtures give the facts of the session, which has no implementation in this test.
// The CapturePair ordering and the reusable press checks are the production functions.
std::optional<Code> RefusalOf(const SessionFacts& facts, const WpdAgentV3Request& request) {
    if (request.press == Press::CapturePair) {
        return WpdAgentV3CapturePairRefusal({
            facts.capturing, facts.hold_unreadable, !facts.holds.empty(), facts.live, !facts.rebaking,
            facts.settings_write_hold, request.seen_serial == facts.placement});
    }
    if (facts.capturing && request.press != Press::StopLive) return Code::CaptureRunning;
    switch (request.press) {
    case Press::StartLive:
        if (facts.live) return Code::LiveRunning;
        break;
    case Press::StopLive:
        if (!facts.live && !facts.capturing) return Code::LiveNotRunning;
        break;
    case Press::AutoFocus:
    case Press::FocusNear:
    case Press::FocusFar:
        if (facts.settings_write_hold) return Code::SettingsWriteHold;
        if (!facts.live) return Code::LiveNotRunning;
        break;
    case Press::StepPosition:
        if (!facts.live) return Code::LiveNotRunning;
        break;
    case Press::ReturnToAutomatic:
        if (!facts.live) return Code::LiveNotRunning;
        if (!facts.manual) return Code::NoManualPosition;
        break;
    case Press::AutoAdjust:
        // The order of the stage 3 session: a capture (above), a stopped live, then no estimate to ask for. A stale seenSerial
        // is not a refusal: the press is taken and the composite rows say it, as for a hand step.
        if (!facts.live) return Code::LiveNotRunning;
        if (facts.no_live_estimate) return Code::AutoAdjustUnavailable;
        break;
    case Press::ReleaseCameraHold:
        if (facts.live) return Code::LiveRunning;
        if (facts.hold_unreadable) return Code::HoldRecordUnreadable;
        if (facts.holds.empty()) return Code::HoldNotFound;
        if (std::ranges::find(facts.holds, request.seen_hold_serial) == facts.holds.end()) return Code::HoldChanged;
        if (facts.hold_move_fails) return Code::HoldMoveFailed;
        break;
    case Press::ApproveCaptureSettings:
        if (facts.settings_mismatch) return Code::SettingsMismatch;
        if (facts.settings == 0) return Code::NoSettingsToApprove;
        if (request.seen_settings_serial != facts.settings) return Code::SettingsSerialChanged;
        break;
    case Press::CapturePair:
    case Press::PrepareRecordingDestination:
    case Press::CameraSettings:
    case Press::MoveAfArea:
    case Press::Recalibration:
    case Press::CaptureOne:
    case Press::MoveAfAreaJoined:
    case Press::AdjustResult:
    case Press::DismissResult:
        break;
    }
    return std::nullopt;
}

Expectation Expect(const WpdAgentV3Request& request, const std::vector<std::string>& aliases) {
    switch (request.operation) {
    case Operation::Hello: return Expectation::ForFirstHello(request.request_id);
    case Operation::State: return Expectation::ForState(request.request_id, aliases);
    case Operation::Press: return Expectation::ForPress(request.request_id, WpdAgentV3PressPayloadOf(request));
    case Operation::Frame: return Expectation::ForFrame(request.request_id, request.camera_alias, aliases);
    case Operation::CompositeFrame: return Expectation::ForCompositeFrame(request.request_id);
    case Operation::RecordingDestinationPreparation:
        return Expectation::ForRecordingDestinationPreparation(request.request_id, aliases);
    case Operation::CameraSettings:
        return Expectation::ForCameraSettings(request.request_id, aliases);
    case Operation::SeamView:
        return Expectation::ForSeamView(request.request_id);
    case Operation::Calibration:
        return Expectation::ForCalibration(request.request_id);
    case Operation::AfArea:
        return Expectation::ForAfArea(request.request_id, aliases);
    case Operation::OneCameraCapture:
        return Expectation::ForOneCameraCapture(request.request_id, aliases);
    case Operation::AfAreaJoined:
        return Expectation::ForAfAreaJoined(request.request_id, aliases);
    case Operation::AfAreaMarks:
        return Expectation::ForAfAreaMarks(request.request_id, aliases);
    case Operation::ResultAdjust:
        return Expectation::ForResultAdjust(request.request_id);
    case Operation::ResultPreview:
        return Expectation::ForResultPreview(request.request_id);
    case Operation::ReadSendsEnded:
        return Expectation::ForSendsEnded(request.request_id);
    case Operation::CompositeOverlap:
        return Expectation::ForCompositeOverlap(request.request_id);
    case Operation::ResultOriginals:
        return Expectation::ForResultOriginals(request.request_id, aliases);
    }
    throw std::logic_error("unknown fixture operation");
}

std::string Rewrite(const WpdAgentV3Response& response, const Expectation& expect, const std::vector<std::string>& aliases) {
    if (!response.success) {
        const auto& payload = std::get<WpdAgentV3RefusalPayload>(response.payload);
        if (payload.code) {
            return BuildWpdAgentV3PressNotAllowed(response.request_id, expect.refused_press.value(), *payload.code);
        }
        return BuildWpdAgentV3Rejection(WpdAgentV3RejectionFromCode(response.result_code).value(), response.request_id);
    }
    if (const auto* hello = std::get_if<WpdAgentV3HelloPayload>(&response.payload)) {
        return BuildWpdAgentV3HelloResponse(response.request_id, *hello);
    }
    if (const auto* state = std::get_if<WpdAgentV3StatePayload>(&response.payload)) {
        return BuildWpdAgentV3StateResponse(response.request_id, *state, aliases);
    }
    if (const auto* press = std::get_if<WpdAgentV3PressPayload>(&response.payload)) {
        return BuildWpdAgentV3PressResponse(response.request_id, *press);
    }
    if (const auto* settings = std::get_if<WpdAgentV3CameraSettings>(&response.payload)) {
        return BuildWpdAgentV3CameraSettingsResponse(response.request_id, *settings, aliases);
    }
    if (const auto* seam_view = std::get_if<WpdAgentV3SeamView>(&response.payload)) {
        return BuildWpdAgentV3SeamViewResponse(response.request_id, *seam_view);
    }
    if (const auto* calibration = std::get_if<WpdAgentV3Calibration>(&response.payload)) {
        return BuildWpdAgentV3CalibrationResponse(response.request_id, *calibration);
    }
    if (const auto* af_area = std::get_if<WpdAgentV3AfArea>(&response.payload)) {
        return BuildWpdAgentV3AfAreaResponse(response.request_id, *af_area);
    }
    if (const auto* joined = std::get_if<WpdAgentV3AfAreaJoinedAnswer>(&response.payload)) {
        return BuildWpdAgentV3AfAreaJoinedResponse(response.request_id, *joined);
    }
    if (const auto* marks = std::get_if<WpdAgentV3AfAreaMarks>(&response.payload)) {
        return BuildWpdAgentV3AfAreaMarksResponse(response.request_id, *marks);
    }
    if (const auto* one_camera = std::get_if<WpdAgentV3OneCameraCapture>(&response.payload)) {
        return BuildWpdAgentV3OneCameraCaptureResponse(response.request_id, *one_camera);
    }
    if (const auto* adjust = std::get_if<WpdAgentV3ResultAdjust>(&response.payload)) {
        return BuildWpdAgentV3ResultAdjustResponse(response.request_id, *adjust);
    }
    if (const auto* preview = std::get_if<WpdAgentV3ResultPreview>(&response.payload)) {
        return BuildWpdAgentV3ResultPreviewResponse(response.request_id, *preview);
    }
    if (const auto* sends_ended = std::get_if<WpdAgentV3SendsEnded>(&response.payload)) {
        return BuildWpdAgentV3SendsEndedResponse(response.request_id, *sends_ended);
    }
    if (const auto* overlap = std::get_if<WpdAgentV3CompositeOverlap>(&response.payload)) {
        return BuildWpdAgentV3CompositeOverlapResponse(response.request_id, *overlap);
    }
    if (const auto* originals = std::get_if<WpdAgentV3ResultOriginals>(&response.payload)) {
        return BuildWpdAgentV3ResultOriginalsResponse(response.request_id, *originals, aliases);
    }
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&response.payload)) {
        return BuildWpdAgentV3FrameResponse(response.request_id, frame->camera_alias, frame->frame_number,
            frame->width, frame->height, frame->jpeg);
    }
    const auto& frame = std::get<WpdAgentV2CompositeFramePayload>(response.payload);
    return BuildWpdAgentV3CompositeFrameResponse(response.request_id, frame.frame_number, frame.placement_serial,
        frame.width, frame.height, frame.seam_column, frame.jpeg);
}

std::string ReadRequest(const JsonValue& item, const fs::path& fixtures) {
    if (const auto file = item.object.find("request"); file != item.object.end()) {
        return ReadFile(fixtures / file->second.string);
    }
    const auto& synthesis = item.object.at("requestSynthesis").object;
    std::string request = ReadFile(fixtures / synthesis.at("from").string);
    request.resize(std::stoull(synthesis.at("padWithTrailingSpacesToTotalBytes").string), ' ');
    return request;
}

std::string JudgePress(
    const WpdAgentV3Request& request, WpdAgentV3PressLedger& ledger, const std::vector<std::string>& aliases,
    const SessionFacts& facts) {
    const auto judgment = WpdAgentV3JudgePress(request, ledger, aliases, [&] { return RefusalOf(facts, request); });
    return BuildWpdAgentV3PressAnswer(request, judgment);
}

void CheckCases(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& cases = index.object.at("cases").array;
    std::set<std::string> ids;
    std::size_t accepts = 0;
    std::size_t refusals = 0;
    std::size_t reader_cases = 0;
    for (const auto& test : cases) {
        const auto& fields = test.object;
        const auto& id = fields.at("id").string;
        Check(ids.insert(id).second, "fixture id is unique", id);
        try {
            const auto& kind = fields.at("kind").string;
            const std::string request = ReadRequest(test, fixtures);
            const auto parsed = ParseWpdAgentV3Request(request, aliases);
            const std::string answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto expectation = parsed.ok ? Expect(parsed.request, aliases) : Expectation::ForRefusal(parsed.request_id);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            if (kind == "reader") {
                ++reader_cases;
                Check(parsed.ok && WpdAgentV3ReaderVerdictName(received.verdict) == fields.at("readerVerdict").string &&
                    received.verdict == WpdAgentV3ReaderVerdict::VersionMismatch && !received.ok, id, "reader version mismatch");
                continue;
            }

            const bool accepts_case = kind == "accept";
            if (accepts_case) ++accepts;
            else ++refusals;
            Check(accepts_case || kind == "refuse", id, "known case kind");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.success == accepts_case, id, "response success bit");
            Check(received.response.result_code == fields.at("resultCode").string, id, "response code");
            const auto compact_answer = Compact(answer);
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            if (!parsed.ok) {
                Check(!accepts_case, id, "accepted request must parse");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                continue;
            }

            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            if (parsed.request.operation == Operation::Press) {
                WpdAgentV3PressLedger ledger;
                if (const auto after = fields.find("after"); after != fields.end()) {
                    for (const auto predecessor : Strings(after->second)) {
                        const auto before = std::ranges::find_if(cases, [&](const JsonValue& row) {
                            return row.object.at("id").string == predecessor;
                        });
                        if (before == cases.end()) throw std::logic_error("unknown fixture predecessor");
                        const auto prior = ParseWpdAgentV3Request(ReadRequest(*before, fixtures), aliases);
                        if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                        const auto facts = Facts(before->object.at("precondition").string, predecessor);
                        const auto prior_answer = ReadFile(fixtures / before->object.at("response").string);
                        Check(JudgePress(prior.request, ledger, aliases, facts) == Compact(prior_answer), id, "predecessor judgment");
                    }
                }
                const auto facts = Facts(fields.at("precondition").string, id);
                Check(JudgePress(parsed.request, ledger, aliases, facts) == compact_answer, id, "press judgment bytes");
            } else {
                Check(accepts_case, id, "non-press accepted request");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts == 48 && refusals == 30 && reader_cases == 2, "fixture case counts");
}

void CheckVersions(const JsonValue& index, const fs::path& fixtures, const fs::path& old_fixtures,
    const std::vector<std::string>& aliases) {
    const auto& cases = index.object.at("v2Codec").object.at("cases").array;
    Check(cases.size() == 1, "v2 codec fixture count");
    for (const auto& item : cases) {
        const auto& fields = item.object;
        const auto request = ReadRequest(item, fixtures);
        const auto older = ParseWpdAgentV2Request(request, aliases);
        Check(!older.ok && WpdAgentV2RejectionCode(older.rejection) == fields.at("resultCode").string,
            "v2 codec refuses v3 request");
        const auto expected = Compact(ReadFile(fixtures / fields.at("response").string));
        Check(BuildWpdAgentV2Rejection(older.rejection, older.request_id) == expected, "v2 rejection fixture bytes");
    }
    for (const char* file : {"hello.request.json", "state.request.json", "press-start.request.json", "composite-frame.request.json"}) {
        const auto old_request = ParseWpdAgentV3Request(ReadFile(old_fixtures / file), aliases);
        Check(!old_request.ok && old_request.rejection == Rejection::WpdDualProtocolRequired, "v3 codec refuses v2 request", file);
    }
}

template <typename Change>
void CheckMutation(const fs::path& fixtures, const char* file, const Expectation& expect, const char* name, Change change) {
    const std::string text = ReadFile(fixtures / file);
    const auto known = ParseWpdAgentV3Response(text, expect);
    Check(known.ok, name, known.violation);
    JsonValue root = Parse(text);
    change(root);
    const auto changed = ParseWpdAgentV3Response(Write(root), expect);
    Check(!changed.ok && changed.verdict == WpdAgentV3ReaderVerdict::Violation, name, "mutated answer must be a violation");
}

void CheckClientValidation(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto state = Expectation::ForState("wd-0002", aliases);
    for (const char* file : {"press-focus-auto.request.json", "press-focus-near.request.json", "press-focus-far.request.json"}) {
        auto request = Parse(ReadFile(fixtures / file));
        At(request, {"payload"}).object["step"] = Value(JsonKind::number, "10");
        const auto extra = ParseWpdAgentV3Request(Write(request), aliases);
        Check(!extra.ok && extra.rejection == Rejection::UnexpectedField, file, "no step parameter from the client");
        At(request, {"payload"}).object.erase("step");
        At(request, {"payload", "cameraAlias"}) = Value(JsonKind::string, "CAM-Z");
        const auto unknown = ParseWpdAgentV3Request(Write(request), aliases);
        Check(!unknown.ok && unknown.rejection == Rejection::UnknownCameraAlias, file, "registered cameras only");
    }
    // The estimate button carries the press id and the seen serial, and nothing a person or a screen could set: a number, a
    // position, a step, a time or a camera is an extra field.
    {
        const auto base = Parse(ReadFile(fixtures / "press-auto-adjust.request.json"));
        for (const auto& [field, value] : {std::pair{"step", Value(JsonKind::number, "10")}, std::pair{"waitMs", Value(JsonKind::number, "500")},
                 std::pair{"x", Value(JsonKind::number, "1")}, std::pair{"cameraAlias", Value(JsonKind::string, "CAM-B")}}) {
            auto request = base;
            At(request, {"payload"}).object[field] = value;
            const auto extra = ParseWpdAgentV3Request(Write(request), aliases);
            Check(!extra.ok && extra.rejection == Rejection::UnexpectedField, "AutoAdjust takes no value", field);
        }
        auto missing = base;
        At(missing, {"payload"}).object.erase("seenSerial");
        const auto without = ParseWpdAgentV3Request(Write(missing), aliases);
        Check(!without.ok && without.rejection == Rejection::UnexpectedField, "AutoAdjust needs the seen serial");
        auto typed = base;
        At(typed, {"payload", "seenSerial"}) = Value(JsonKind::string, "0");
        const auto wrong = ParseWpdAgentV3Request(Write(typed), aliases);
        Check(!wrong.ok && wrong.rejection == Rejection::InvalidFieldType, "the seen serial of AutoAdjust is a number");
        const auto parsed = ParseWpdAgentV3Request(Write(base), aliases);
        Check(parsed.ok && parsed.request.press == Press::AutoAdjust && parsed.request.seen_serial == 0U && parsed.request.camera_alias.empty(),
            "AutoAdjust reads its seen serial only");
        bool refused_code = false;
        try {
            (void)BuildWpdAgentV3PressNotAllowed("wd-0016", Press::AutoAdjust, Code::FocusUnavailable);
        } catch (const WpdAgentBuildError&) {
            refused_code = true;
        }
        Check(refused_code, "AutoAdjust is refused only with its own codes");
        Check(BuildWpdAgentV3PressNotAllowed("wd-0016", Press::AutoAdjust, Code::AutoAdjustUnavailable)
                  .ends_with(R"("payload":{"detail":"the press is not allowed in the current state","code":"autoAdjustUnavailable"}})"),
            "the refusal of AutoAdjust carries autoAdjustUnavailable");
    }

    const auto hello_request = ParseWpdAgentV3Request(ReadFile(fixtures / "hello.request.json"), aliases);
    const auto hello = Expect(hello_request.request, aliases);
    const auto capture_request = ParseWpdAgentV3Request(ReadFile(fixtures / "refuse-capture-live-not-running.request.json"), aliases);
    const auto capture = Expect(capture_request.request, aliases);
    const auto mutate = [&](const char* sample, const Expectation& expect, const char* name,
                            std::initializer_list<std::string_view> path, JsonValue replacement) {
        CheckMutation(fixtures, sample, expect, name, [&](JsonValue& root) { At(root, path) = std::move(replacement); });
    };

    mutate("state-live-ready.response.json", state, "running focus cannot accept another action",
        {"payload", "focus", "0", "status"}, Value(JsonKind::string, "running"));
    mutate("state-live-ready.response.json", state, "focus camera order",
        {"payload", "focus", "0", "alias"}, Value(JsonKind::string, "CAM-B"));
    const auto composite = Expectation::ForCompositeFrame("wd-0007");
    const auto sample = "composite-frame.response.json";
    const auto parsed = ParseWpdAgentV3Response(ReadFile(fixtures / sample), composite);
    const auto* frame = std::get_if<WpdAgentV2CompositeFramePayload>(&parsed.response.payload);
    Check(parsed.ok && frame && frame->seam_column == 16U, "the composite picture carries its seam column");
    if (frame) {
        for (const auto column : {0U, frame->width - 1U}) {
            const auto packet = BuildWpdAgentV3CompositeFrameResponse("wd-0007", frame->frame_number, frame->placement_serial,
                frame->width, frame->height, column, frame->jpeg);
            const auto reply = ParseWpdAgentV3Response(packet, composite);
            const auto* read = std::get_if<WpdAgentV2CompositeFramePayload>(&reply.response.payload);
            Check(reply.ok && read && read->seam_column == column, "the first and last columns are valid");
        }
        bool rejected = false;
        try {
            (void)BuildWpdAgentV3CompositeFrameResponse("wd-0007", frame->frame_number, frame->placement_serial,
                frame->width, frame->height, frame->width, frame->jpeg);
        } catch (const WpdAgentBuildError&) {
            rejected = true;
        }
        Check(rejected, "a writer cannot send a column outside the picture");
    }
    mutate(sample, composite, "a negative seam column is invalid", {"payload", "seamColumn"}, Value(JsonKind::number, "-1"));
    mutate(sample, composite, "the seam column is a number", {"payload", "seamColumn"}, Value(JsonKind::string, "16"));
    for (const char* file : {"composite-frame-seam-missing.response.json", "composite-frame-seam-outside.response.json"}) {
        const auto invalid = ParseWpdAgentV3Response(ReadFile(fixtures / file), composite);
        Check(!invalid.ok && invalid.verdict == WpdAgentV3ReaderVerdict::Violation, file);
    }

    mutate("refuse-capture-live-not-running.response.json", capture, "1 PressNotAllowed code belongs to the press",
        {"payload", "code"}, Value(JsonKind::string, "holdChanged"));
    CheckMutation(fixtures, "refuse-capture-live-not-running.response.json", capture, "1 PressNotAllowed needs a code",
        [](JsonValue& root) { At(root, {"payload"}).object.erase("code"); });
    CheckMutation(fixtures, "hello.response.json", hello, "2 press refusal order",
        [](JsonValue& root) {
            auto& table = At(root, {"payload", "pressRefusals"}).array;
            std::swap(table.at(0), table.at(1));
        });
    mutate("state-hold-power-cycle.response.json", state, "3 equivalent capture/press reasons",
        {"payload", "capture", "allowed", "reason"}, Value(JsonKind::string, "another reason"));
    mutate("state-hold-power-cycle.response.json", state, "4 hold prevents capture",
        {"payload", "capture", "allowed", "code"}, Value(JsonKind::string, "liveNotRunning"));
    CheckMutation(fixtures, "state-hold-unknown-record.response.json", state, "5 unique hold serials",
        [](JsonValue& root) {
            At(root, {"payload", "holds", "1", "holdSerial"}) = At(root, {"payload", "holds", "0", "holdSerial"});
        });
    CheckMutation(fixtures, "state-capture-composite-warning.response.json", state, "6 warning codes are unique",
        [](JsonValue& root) {
            auto& warnings = At(root, {"payload", "capture", "result", "warnings"}).array;
            warnings.at(1) = warnings.at(0);
        });
    mutate("state-capture-composite-warning.response.json", state, "7 original camera aliases are unique",
        {"payload", "capture", "result", "images", "2", "cameraAlias"}, Value(JsonKind::string, "CAM-A"));
    mutate("state-capture-composite-warning.response.json", state, "8 overLine follows the seam gate",
        {"payload", "capture", "result", "record", "overLine"}, Value(JsonKind::boolean, {}, false));
    mutate("state-capture-deadline.response.json", state, "8 deadline evidence matches camera side",
        {"payload", "capture", "result", "record", "pastDeadline"}, Value(JsonKind::boolean, {}, false));
    mutate("state-capture-composite.response.json", state, "9 ended has a result",
        {"payload", "capture", "result"}, JsonValue{});
    mutate("state-live-manual.response.json", state, "10 return to automatic requires a manual position",
        {"payload", "placement", "source"}, Value(JsonKind::string, "fixed-condition"));
    // Check 16: the estimate button is offered only to a running live outside a capture.
    for (const char* file : {"state-initial.response.json", "state-capture-capturing.response.json"}) {
        CheckMutation(fixtures, file, state, "16 AutoAdjust needs a running live outside a capture",
            [](JsonValue& root) {
                auto& row = At(root, {"payload", "presses", "10"}).object;
                Check(row.at("press").string == "AutoAdjust", "the eleventh press is AutoAdjust");
                row.at("allowed") = Value(JsonKind::boolean, {}, true);
                row.at("reason") = Value(JsonKind::string);
            });
    }
    // The two positions from the estimate read back, and a source that is not one of the six is not.
    for (const char* source : {"auto-start", "auto-button"}) {
        auto shown = Parse(ReadFile(fixtures / "state-live-auto-adjusted.response.json"));
        At(shown, {"payload", "placement", "source"}) = Value(JsonKind::string, source);
        const auto read = ParseWpdAgentV3Response(Write(shown), state);
        const auto* payload = read.ok ? std::get_if<WpdAgentV3StatePayload>(&read.response.payload) : nullptr;
        Check(payload && WpdAgentV3PlacementSourceName(payload->placement.source) == source, "an estimated position reads back", source);
    }
    mutate("state-live-auto-adjusted.response.json", state, "10 a placement source is one of the six",
        {"payload", "placement", "source"}, Value(JsonKind::string, "auto"));
    // An Agent or a sample of the table of ten presses (before AutoAdjust) is not this agreement: its hello and its state are
    // refused, so the client stops at the hello and uses no Agent of the other table.
    CheckMutation(fixtures, "hello.response.json", hello, "the hello of the table of ten presses",
        [](JsonValue& root) { At(root, {"payload", "presses"}).array.pop_back(); });
    CheckMutation(fixtures, "hello.response.json", hello, "the hello of the sixteen refusal codes",
        [](JsonValue& root) { At(root, {"payload", "pressRefusals"}).array.pop_back(); });
    CheckMutation(fixtures, "state-live.response.json", state, "the state of the table of ten presses",
        [](JsonValue& root) { At(root, {"payload", "presses"}).array.pop_back(); });
    mutate("state-live.response.json", state, "11 unread settings have no serial",
        {"payload", "settings", "settingsSerial"}, Value(JsonKind::number, "1"));
    mutate("state-live-manual.response.json", state, "12 absent photo tilt cannot be old",
        {"payload", "level", "0", "photoTilt", "old"}, Value(JsonKind::boolean, {}, true));
    mutate("state-live.response.json", state, "12 present photo tilt must explain the mark",
        {"payload", "level", "0", "photoTilt", "text"}, Value(JsonKind::array));
    CheckMutation(fixtures, "state-capture-capturing.response.json", state, "13 capture blocks a hand step",
        [](JsonValue& root) {
            auto& step = At(root, {"payload", "presses", "2"}).object;
            step.at("allowed") = Value(JsonKind::boolean, {}, true);
            step.at("reason") = Value(JsonKind::string);
        });
    mutate("state-capture-composite.response.json", state, "14 run id shape",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-1"));
    mutate("state-capture-composite.response.json", state, "14 first run id part fits the record store",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-" + std::string(14, '1') + "-1"));
    mutate("state-capture-composite.response.json", state, "14 second run id part fits the record store",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-1-" + std::string(11, '1')));
    mutate("state-capture-composite.response.json", state, "14 digest shape",
        {"payload", "capture", "result", "images", "0", "sha256"}, Value(JsonKind::string, std::string(63, 'b')));
    mutate("state-capture-composite.response.json", state, "14 run id is structural only",
        {"payload", "capture", "result", "rows", "0", "text"}, Value(JsonKind::string, "Result run-71-9"));
    mutate("hello.response.json", hello, "14 run id cannot appear before a result exists",
        {"payload", "pressRefusals", "0", "text"}, Value(JsonKind::string, "Result run-71-9"));
    mutate("state-capture-composite.response.json", state, "14 digest is structural only",
        {"payload", "capture", "result", "rows", "0", "text"}, Value(JsonKind::string, std::string(64, 'b')));
    mutate("state-capture-composite-warning.response.json", state, "camera alias is not part of a warning",
        {"payload", "capture", "result", "warnings", "0", "text"}, Value(JsonKind::string, "Check CAM-A"));
    mutate("state-live.response.json", state, "camera alias is not part of the settings confirmation",
        {"payload", "settings", "confirm", "text"}, Value(JsonKind::string, "Check CAM-A"));

    auto boundary = Parse(ReadFile(fixtures / "state-capture-composite.response.json"));
    At(boundary, {"payload", "capture", "result", "runId"}) =
        Value(JsonKind::string, "run-" + std::string(13, '1') + "-" + std::string(10, '1'));
    At(boundary, {"payload", "capture", "result", "images", "0", "sha256"}) = Value(JsonKind::string, std::string(64, 'A'));
    const auto boundary_response = ParseWpdAgentV3Response(Write(boundary), state);
    Check(boundary_response.ok, "14 longest run id and uppercase wire digest", boundary_response.violation);

    auto seam_line = Parse(ReadFile(fixtures / "state-capture-composite.response.json"));
    At(seam_line, {"payload", "capture", "result", "record", "tolerance", "source"}) =
        Value(JsonKind::string, "seam-line");
    const auto seam_line_response = ParseWpdAgentV3Response(Write(seam_line), state);
    Check(seam_line_response.ok, "8 capture record seam-line tolerance source", seam_line_response.violation);

    // The last result survives StartLive. Its old camera outcome describes the shot,
    // while the live cameras describe the current session.
    auto restarted = Parse(ReadFile(fixtures / "state-capture-composite.response.json"));
    auto stopped = Parse(ReadFile(fixtures / "state-capture-failed.response.json"));
    At(restarted, {"payload", "capture", "result"}) = At(stopped, {"payload", "capture", "result"});
    const auto read = ParseWpdAgentV3Response(Write(restarted), state);
    Check(read.ok, "an ended failed shot survives a later StartLive", read.violation);
}

std::string PressId(std::uint32_t sequence) {
    std::array<char, 8> suffix{};
    const auto encoded = std::to_chars(suffix.data(), suffix.data() + suffix.size(), sequence, 16);
    if (encoded.ec != std::errc{}) throw std::logic_error("invalid test press id");
    const std::size_t length = static_cast<std::size_t>(encoded.ptr - suffix.data());
    return std::string(32U - length, '0') + std::string(suffix.data(), length);
}

void CheckPressLedger(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    WpdAgentV3PressLedger ledger;
    WpdAgentV3Request press;
    press.operation = Operation::Press;
    press.press = Press::CapturePair;
    press.press_id = PressId(1);
    int callbacks = 0;
    const auto refuse = [&]() -> std::optional<Code> { ++callbacks; return Code::CameraHold; };
    const auto denied = WpdAgentV3JudgePress(press, ledger, aliases, refuse);
    Check(denied.rejection == Rejection::PressNotAllowed && denied.code == Code::CameraHold && denied.IdRemembered(),
        "denied press id remembered");
    press.press = Press::StepPosition;
    press.camera_alias = aliases.at(1);
    const auto replay = WpdAgentV3JudgePress(press, ledger, aliases, refuse);
    Check(replay.rejection == Rejection::PressAlreadySeen && callbacks == 1, "id cannot cross tables");
    Check(ledger.Remember(Press::StepPosition, PressId(2)) == Outcome::Fresh &&
        ledger.Remember(Press::StartLive, PressId(2)) == Outcome::AlreadySeen, "step id cannot be reused for a control");
    Check(ledger.Remember(Press::StepPosition, PressId(2)) == Outcome::AlreadySeen, "step id cannot be reused for a step");
    Check(ledger.Remember(Press::CapturePair, PressId(1)) == Outcome::AlreadySeen, "control id cannot be reused for a control");

    for (std::uint32_t i = 0; i + 1 < kWpdAgentV3ControlLedgerCapacity; ++i) {
        Check(ledger.Remember(Press::StartLive, PressId(100U + i)) == Outcome::Fresh, "fill control ledger");
    }
    for (std::uint32_t i = 0; i + 1 < kWpdAgentV3StepLedgerCapacity; ++i) {
        Check(ledger.Remember(Press::StepPosition, PressId(70000U + i)) == Outcome::Fresh, "fill step ledger");
    }
    Check(ledger.ControlSize() == 65536U && ledger.StepSize() == 65536U, "ledger capacities");
    press.press_id = PressId(3);
    Check(WpdAgentV3JudgePress(press, ledger, aliases, refuse).rejection == Rejection::PressIdTableFull,
        "full step ledger rejects new steps");
    press.press = Press::StartLive;
    Check(WpdAgentV3JudgePress(press, ledger, aliases, refuse).rejection == Rejection::PressIdTableFull,
        "full control ledger rejects new controls");
    press.press = Press::PrepareRecordingDestination;
    Check(WpdAgentV3JudgePress(press, ledger, aliases, refuse).rejection == Rejection::PressIdTableFull,
        "full control ledger rejects preparation before the session is called");
    press.press = Press::StopLive;
    const auto stop = [&]() -> std::optional<Code> { ++callbacks; return std::nullopt; };
    const auto judged_stop = WpdAgentV3JudgePress(press, ledger, aliases, stop);
    Check(!judged_stop.rejection && judged_stop.ledger_outcome == Outcome::FreshNotRemembered && callbacks == 2,
        "StopLive reaches the session even when the control ledger is full");
    press.press_id = PressId(1);
    Check(WpdAgentV3JudgePress(press, ledger, aliases, stop).rejection == Rejection::PressAlreadySeen && callbacks == 2,
        "StopLive does not reuse an old id");
}

// The focus presses have a table of their own: refused focus presses, however many, do not refuse a capture or a start, and an id is
// still single-use across the tables.
void CheckFocusPressLedger(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    WpdAgentV3PressLedger ledger;
    WpdAgentV3Request press;
    press.operation = Operation::Press;
    press.camera_alias = aliases.at(1);
    const auto busy = []() -> std::optional<Code> { return Code::FocusUnavailable; };
    const auto allowed = []() -> std::optional<Code> { return std::nullopt; };
    std::uint32_t refused = 0;
    // As many refused focus presses as the control table holds: were they remembered there, it would be full and the capture and the start
    // below would be refused. The focus table must hold that many for every one of them to be remembered.
    static_assert(kWpdAgentV3ControlLedgerCapacity <= kWpdAgentV3FocusLedgerCapacity);
    for (std::uint32_t i = 0; i < kWpdAgentV3ControlLedgerCapacity; ++i) {
        press.press = i % 3 == 0 ? Press::AutoFocus : i % 3 == 1 ? Press::FocusNear : Press::FocusFar;
        press.press_id = PressId(0x100000U + i);
        const auto judged = WpdAgentV3JudgePress(press, ledger, aliases, busy);
        if (judged.rejection == Rejection::PressNotAllowed && judged.IdRemembered()) ++refused;
    }
    Check(refused == kWpdAgentV3ControlLedgerCapacity && ledger.FocusSize() == refused && ledger.ControlSize() == 0U,
        "refused focus presses are remembered in the focus table only");
    press.press = Press::CapturePair;
    press.press_id = PressId(1);
    Check(!WpdAgentV3JudgePress(press, ledger, aliases, allowed).rejection, "a capture is judged after many refused focus presses");
    press.press = Press::StartLive;
    press.press_id = PressId(2);
    Check(!WpdAgentV3JudgePress(press, ledger, aliases, allowed).rejection, "a start is judged after many refused focus presses");
    Check(ledger.Remember(Press::AutoFocus, PressId(1)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::StartLive, PressId(0x100000U)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::StepPosition, PressId(0x100001U)) == Outcome::AlreadySeen,
        "an id is single-use across the focus, control and step tables");
    for (std::uint32_t i = static_cast<std::uint32_t>(ledger.FocusSize()); i < kWpdAgentV3FocusLedgerCapacity; ++i) {
        Check(ledger.Remember(Press::FocusNear, PressId(0x200000U + i)) == Outcome::Fresh, "fill focus ledger");
    }
    Check(ledger.FocusSize() == 65536U, "focus ledger capacity");
    // The estimate button is in the step table: a press of it while an estimate runs is taken and does nothing, and many of them
    // leave the control table to the capture and the start.
    const auto control_before = ledger.ControlSize();
    const auto step_before = ledger.StepSize();
    Check(ledger.Remember(Press::AutoAdjust, PressId(0x300000U)) == Outcome::Fresh && ledger.StepSize() == step_before + 1U &&
        ledger.ControlSize() == control_before, "AutoAdjust is remembered in the step table");
    Check(ledger.Remember(Press::StepPosition, PressId(0x300000U)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::StartLive, PressId(0x300000U)) == Outcome::AlreadySeen,
        "an AutoAdjust id is single-use across the tables");
    press.press = Press::FocusFar;
    press.press_id = PressId(3);
    Check(WpdAgentV3JudgePress(press, ledger, aliases, busy).rejection == Rejection::PressIdTableFull,
        "a full focus ledger refuses a new focus press");
    press.press = Press::CapturePair;
    press.press_id = PressId(4);
    Check(!WpdAgentV3JudgePress(press, ledger, aliases, allowed).rejection, "a full focus ledger does not refuse a capture");
}

void CheckRecordingDestinationPreparation(const std::vector<std::string>& aliases) {
    using Status = WpdAgentV3RecordingDestinationPreparationStatus;
    WpdAgentV3Request query;
    query.request_id = "wd-7100";
    query.operation = Operation::RecordingDestinationPreparation;
    const auto request = BuildWpdAgentV3Request(query);
    Check(request.ends_with(R"("operation":"recordingDestinationPreparation","payload":{}})"),
        "the preparation query has an empty payload");
    const auto disabled = ParseWpdAgentV3Request(request, aliases);
    Check(!disabled.ok && disabled.rejection == Rejection::UnsupportedOperation,
        "the legacy stage 3 parser refuses preparation queries");
    const auto expectation = Expect(query, aliases);
    const auto unsupported = BuildWpdAgentV3Rejection(disabled.rejection, disabled.request_id);
    Check(unsupported.ends_with(R"("resultCode":"UnsupportedOperation","payload":{"detail":"the operation is not supported"}})"),
        "the capability probe receives the legacy refusal");
    Check(ParseWpdAgentV3Response(unsupported, expectation).ok, "the preparation reader accepts the legacy refusal");
    const auto wrong_refusal = BuildWpdAgentV3Rejection(Rejection::UnknownDirection, query.request_id);
    Check(!ParseWpdAgentV3Response(wrong_refusal, expectation).ok, "the preparation reader rejects unrelated refusals");

    const auto enabled = ParseWpdAgentV3Request(request, aliases, true);
    Check(enabled.ok && enabled.request.operation == query.operation, "the enabled parser accepts the query");
    auto extra_query = Parse(request);
    At(extra_query, {"payload"}).object.emplace("alias", Value(JsonKind::string, "CAM-B"));
    Check(ParseWpdAgentV3Request(Write(extra_query), aliases, true).rejection == Rejection::UnexpectedField,
        "the preparation query rejects a camera selector");

    const WpdAgentV3RecordingDestinationPreparation idle{
        Status::Idle, true, {}, {{"CAM-A", "Waiting"}, {"CAM-B", "Waiting"}}};
    const auto status = BuildWpdAgentV3RecordingDestinationPreparationResponse(query.request_id, idle, aliases);
    Check(status.ends_with(
        R"("resultCode":"RecordingDestinationPreparation","payload":{"status":"idle","allowed":true,"reason":"","rows":[{"alias":"CAM-A","text":"Waiting"},{"alias":"CAM-B","text":"Waiting"}]}})"),
        "the preparation status has the agreed fields and registered order");
    const auto parsed_status = ParseWpdAgentV3Response(status, expectation);
    Check(parsed_status.ok &&
        std::get<WpdAgentV3RecordingDestinationPreparation>(parsed_status.response.payload).allowed,
        "the preparation response reports the registered pair");
    const auto corrupt_status = [&](std::initializer_list<std::string_view> path, JsonValue value, const char* name) {
        auto json = Parse(status);
        At(json, path) = std::move(value);
        Check(!ParseWpdAgentV3Response(Write(json), expectation).ok, name);
    };
    corrupt_status({"payload", "status"}, Value(JsonKind::string, "running"), "preparation cannot be allowed while running");
    corrupt_status({"payload", "allowed"}, Value(JsonKind::boolean, {}, false), "blocked preparation requires a reason");
    corrupt_status({"payload", "rows", "0", "alias"}, Value(JsonKind::string, "CAM-B"), "preparation rejects repeat aliases");
    corrupt_status({"payload", "rows", "1", "text"}, Value(JsonKind::string, "CAM-B"), "preparation rejects aliases in text");

    WpdAgentV3Request press;
    press.request_id = "wd-7101";
    press.operation = Operation::Press;
    press.press = Press::PrepareRecordingDestination;
    press.press_id = PressId(1);
    const auto command = BuildWpdAgentV3Request(press);
    Check(ParseWpdAgentV3Request(command, aliases).rejection == Rejection::UnknownPress,
        "the legacy stage 3 parser refuses the preparation press");
    const auto parsed_press = ParseWpdAgentV3Request(command, aliases, true);
    Check(parsed_press.ok && parsed_press.request.press == press.press, "the enabled parser accepts the preparation press");
    auto extra_press = Parse(command);
    At(extra_press, {"payload"}).object.emplace("value", Value(JsonKind::number, "1"));
    Check(ParseWpdAgentV3Request(Write(extra_press), aliases, true).rejection == Rejection::UnexpectedField,
        "the preparation press rejects a destination value");

    WpdAgentV3PressLedger ledger;
    int callbacks = 0;
    const auto accept = [&]() -> std::optional<Code> { ++callbacks; return std::nullopt; };
    const auto judgment = WpdAgentV3JudgePress(parsed_press.request, ledger, aliases, accept);
    auto ack = BuildWpdAgentV3PressAnswer(press, judgment);
    const auto press_expectation = Expect(press, aliases);
    Check(judgment.IdRemembered() && ParseWpdAgentV3Response(ack, press_expectation).ok,
        "the preparation press uses the normal ledger and acknowledgement");
    auto wrong_ack = Parse(ack);
    At(wrong_ack, {"payload", "pressId"}) = Value(JsonKind::string, PressId(2));
    Check(!ParseWpdAgentV3Response(Write(wrong_ack), press_expectation).ok, "preparation acknowledgement must echo its press id");
    press.press = Press::StartLive;
    Check(WpdAgentV3JudgePress(press, ledger, aliases, accept).rejection == Rejection::PressAlreadySeen && callbacks == 1,
        "a preparation press id is single use across control presses");
}

// The camera settings (optional, #416): the samples of the section `cameraSettings` of the index, read and written back byte for
// byte; the press names a camera, an item and the place of an entry, never a value; an Agent without the settings refuses both
// the operation and the press as unknown; the fixed tables of v3 do not change; the press has a table of ids of its own.
void CheckCameraSettings(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("cameraSettings").object;
    const auto names = [&](const char* field, const auto& expected) {
        Check(std::ranges::equal(Strings(section.at(field)), expected), "camera settings index names/order", field);
    };
    names("actions", kWpdAgentV3CameraSettingsActionNames);
    names("items", kWpdAgentV3CameraSettingsItemNames);
    names("rowItems", kWpdAgentV3CameraSettingsRowItemNames);
    names("steps", kWpdAgentV3CameraSettingsStepNames);
    names("controls", kWpdAgentV3CameraSettingsControlNames);
    std::vector<std::string_view> codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::CameraSettings)) codes.push_back(WpdAgentV3PressCodeName(code));
    names("pressCodes", codes);
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::CameraSettings) &&
        section.at("press").string == WpdAgentV3PressName(Press::CameraSettings), "camera settings index names");
    const auto& limits = section.at("limits").object;
    Check(limits.at("maxEntry").string == std::to_string(kWpdAgentV3CameraSettingsMaxEntry) &&
        limits.at("maxViewLines").string == std::to_string(kWpdAgentV3CameraSettingsMaxViewLines) &&
        limits.at("ledgerCapacity").string == std::to_string(kWpdAgentV3SettingsLedgerCapacity), "camera settings index limits");

    // The fixed tables of hello and of the refusals are the ones before: the press and its codes are outside them.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U &&
        std::ranges::find(kWpdAgentV3Presses, Press::CameraSettings) == kWpdAgentV3Presses.end(),
        "the camera settings press is outside the fixed press table");
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("CameraSettings") == std::string::npos && hello.find("cameraSettings") == std::string::npos,
        "hello does not name the camera settings");

    std::size_t accepts = 0, refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            const bool offered = fields.at("offered").boolean;
            const bool accept = fields.at("kind").string == "accept";
            (accept ? accepts : refusals) += 1;
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, offered);
            const auto compact_answer = Compact(answer);
            if (!parsed.ok) {
                Check(!accept, id, "an accepted request is read");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, fields.at("operation").string == "press"
                        ? Expectation::ForPressRefusal(parsed.request_id, Press::CameraSettings)
                        : Expectation::ForCameraSettings(parsed.request_id, aliases));
                Check(received.ok && !received.response.success && received.response.result_code == fields.at("resultCode").string,
                    id, "the refusal is read");
                continue;
            }
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.result_code == fields.at("resultCode").string, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            if (parsed.request.operation == Operation::Press) {
                WpdAgentV3PressLedger ledger;
                std::optional<Code> code;
                if (const auto session = fields.find("sessionCode"); session != fields.end()) {
                    code = WpdAgentV3PressCodeFromName(session->second.string);
                }
                const auto judgment = WpdAgentV3JudgePress(parsed.request, ledger, aliases, [&] { return code; });
                Check(BuildWpdAgentV3PressAnswer(parsed.request, judgment) == compact_answer, id, "press judgment bytes");
                Check(ledger.SettingsSize() == 1U && ledger.ControlSize() == 0U, id, "the press id is in the settings table");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts == 10U && refusals == 6U, "camera settings fixture case counts");

    // A press of every action, as the operator app writes it: what it carries, and that nothing else may ride on it.
    const auto pick_request = ParseWpdAgentV3Request(ReadFile(fixtures / "camera-settings-press-pick.request.json"), aliases, false, true);
    Check(pick_request.ok && pick_request.request.settings_action == WpdAgentV3CameraSettingsAction::Pick &&
        pick_request.request.camera_alias == "CAM-B" && pick_request.request.settings_item == WpdAgentV3CameraSettingsItem::Iso &&
        pick_request.request.settings_entry == 2U && pick_request.request.seen_panel_serial == 1U, "a pick is read");
    std::uint32_t sequence = 0x500000U;
    for (std::size_t index = 0; index < kWpdAgentV3CameraSettingsActionNames.size(); ++index) {
        const auto action = static_cast<WpdAgentV3CameraSettingsAction>(index);
        const std::string name(kWpdAgentV3CameraSettingsActionNames[index]);
        WpdAgentV3Request press;
        press.request_id = "wd-7200";
        press.operation = Operation::Press;
        press.press = Press::CameraSettings;
        press.press_id = PressId(++sequence);
        press.settings_action = action;
        press.camera_alias = "CAM-A";
        press.settings_item = WpdAgentV3CameraSettingsItem::Metering;
        press.settings_entry = kWpdAgentV3CameraSettingsMaxEntry;
        press.seen_panel_serial = kWpdAgentV3MaxCounter;
        press.seen_view_serial = 1U;
        const auto written = BuildWpdAgentV3Request(press);
        const auto read = ParseWpdAgentV3Request(written, aliases, false, true);
        Check(read.ok && read.request.settings_action == action && BuildWpdAgentV3Request(read.request) == written, name, "round trip");
        Check(ParseWpdAgentV3Request(written, aliases).rejection == Rejection::UnknownPress, name, "an Agent without the settings");
        Check(ParseWpdAgentV3Request(written, aliases, true, false).rejection == Rejection::UnknownPress, name,
            "the preparation does not open the settings");
        // A value, a property code, a number to write or a field of another action is refused before the session sees it.
        for (const char* extra : {"value", "code", "propertyCode", "raw", "current", "before", "valueLabel", "seenSerial", "direction"}) {
            auto json = Parse(written);
            At(json, {"payload"}).object.emplace(extra, Value(JsonKind::number, "200"));
            Check(ParseWpdAgentV3Request(Write(json), aliases, false, true).rejection == Rejection::UnexpectedField, name, extra);
        }
        for (const auto& field : wpd_agent_v3_detail::CameraSettingsFieldNames(action)) {
            if (field == "press") continue;
            auto json = Parse(written);
            At(json, {"payload"}).object.erase(std::string(field));
            Check(ParseWpdAgentV3Request(Write(json), aliases, false, true).rejection == Rejection::UnexpectedField, name,
                std::string("missing ") + std::string(field));
        }
        // Every field of every other action is extra here.
        for (const char* other : {"cameraAlias", "item", "entry", "seenPanelSerial", "seenViewSerial"}) {
            const auto fields = wpd_agent_v3_detail::CameraSettingsFieldNames(action);
            if (std::ranges::find(fields, std::string_view(other)) != fields.end()) continue;
            auto json = Parse(written);
            At(json, {"payload"}).object.emplace(other, Value(JsonKind::number, "1"));
            Check(ParseWpdAgentV3Request(Write(json), aliases, false, true).rejection == Rejection::UnexpectedField, name,
                std::string("extra ") + other);
        }
    }

    // The ranges, the names and the order of the refusals.
    const auto pick_json = [&] { return Parse(ReadFile(fixtures / "camera-settings-press-pick.request.json")); };
    const auto refused_with = [&](std::initializer_list<std::string_view> path, JsonValue value) {
        auto json = pick_json();
        At(json, path) = std::move(value);
        return ParseWpdAgentV3Request(Write(json), aliases, false, true);
    };
    Check(refused_with({"payload", "entry"}, Value(JsonKind::number, "1024")).ok, "the last entry a camera can list");
    Check(refused_with({"payload", "entry"}, Value(JsonKind::number, "1025")).rejection == Rejection::InvalidFieldType, "an entry past the list");
    Check(refused_with({"payload", "entry"}, Value(JsonKind::number, "-1")).rejection == Rejection::InvalidFieldType, "a negative entry");
    Check(refused_with({"payload", "entry"}, Value(JsonKind::number, "1.5")).rejection == Rejection::InvalidFieldType, "a fraction entry");
    Check(refused_with({"payload", "entry"}, Value(JsonKind::string, "2")).rejection == Rejection::InvalidFieldType, "an entry as text");
    Check(refused_with({"payload", "seenPanelSerial"}, Value(JsonKind::number, "0")).rejection == Rejection::InvalidFieldType,
        "a panel serial of 0");
    Check(refused_with({"payload", "seenPanelSerial"}, Value(JsonKind::number, "2147483648")).rejection == Rejection::InvalidFieldType,
        "a panel serial past the counter");
    for (const char* item : {"exposureMode", "isoAuto", "exposureCompensation", "ISO", "pictureControl", ""}) {
        Check(refused_with({"payload", "item"}, Value(JsonKind::string, item)).rejection == Rejection::InvalidFieldType,
            "an item other than the five", item);
    }
    Check(refused_with({"payload", "cameraAlias"}, Value(JsonKind::string, "CAM-C")).rejection == Rejection::UnknownCameraAlias,
        "a camera that is not registered");
    Check(refused_with({"payload", "cameraAlias"}, Value(JsonKind::string, "cam-b")).rejection == Rejection::UnknownCameraAlias,
        "an alias in another case");
    Check(refused_with({"payload", "action"}, Value(JsonKind::string, "writeValue")).rejection == Rejection::UnknownPress,
        "an action that is not one of the ten");
    Check(refused_with({"payload", "action"}, Value(JsonKind::number, "1")).rejection == Rejection::InvalidFieldType,
        "an action that is not text");
    Check(refused_with({"payload", "pressId"}, Value(JsonKind::string, "1")).rejection == Rejection::InvalidPressId, "a press id of the wrong shape");
    {
        auto json = pick_json();
        At(json, {"payload"}).object.erase("action");
        Check(ParseWpdAgentV3Request(Write(json), aliases, false, true).rejection == Rejection::UnexpectedField, "a press without its action");
    }

    // The operation: no field, and an Agent without the settings does not know it.
    WpdAgentV3Request query;
    query.request_id = "wd-7201";
    query.operation = Operation::CameraSettings;
    const auto query_json = BuildWpdAgentV3Request(query);
    Check(query_json.ends_with(R"("operation":"cameraSettings","payload":{}})"), "the settings query has an empty payload");
    Check(ParseWpdAgentV3Request(query_json, aliases).rejection == Rejection::UnsupportedOperation &&
        ParseWpdAgentV3Request(query_json, aliases, true, false).rejection == Rejection::UnsupportedOperation,
        "an Agent without the settings refuses the query");
    auto query_with_alias = Parse(query_json);
    At(query_with_alias, {"payload"}).object.emplace("cameraAlias", Value(JsonKind::string, "CAM-B"));
    Check(ParseWpdAgentV3Request(Write(query_with_alias), aliases, false, true).rejection == Rejection::UnexpectedField,
        "the settings query takes no field");
    const auto query_expectation = Expectation::ForCameraSettings(query.request_id, aliases);
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnknownDirection, query.request_id), query_expectation).ok,
        "the settings reader refuses a refusal of another operation");

    // The press ids of the settings have a table of their own: picks do not fill the table a capture and a start need.
    {
        using Outcome = WpdAgentV3PressLedger::Outcome;
        WpdAgentV3PressLedger ledger;
        WpdAgentV3Request press = pick_request.request;
        const auto allowed = []() -> std::optional<Code> { return std::nullopt; };
        // As many picks as the control table holds: were they remembered there, it would be full and the capture below would be refused.
        static_assert(kWpdAgentV3ControlLedgerCapacity <= kWpdAgentV3SettingsLedgerCapacity);
        for (std::uint32_t i = 0; i < kWpdAgentV3ControlLedgerCapacity; ++i) {
            press.press_id = PressId(0x600000U + i);
            Check(!WpdAgentV3JudgePress(press, ledger, aliases, allowed).rejection, "fill with picks");
        }
        Check(ledger.ControlSize() == 0U && ledger.SettingsSize() == kWpdAgentV3ControlLedgerCapacity,
            "the picks are in the settings table only");
        WpdAgentV3Request capture;
        capture.operation = Operation::Press;
        capture.press = Press::CapturePair;
        capture.press_id = PressId(1);
        Check(!WpdAgentV3JudgePress(capture, ledger, aliases, allowed).rejection, "a capture is judged after many picks");
        Check(ledger.Remember(Press::StartLive, PressId(0x600000U)) == Outcome::AlreadySeen &&
            ledger.Remember(Press::CameraSettings, PressId(1)) == Outcome::AlreadySeen, "an id is single-use across the settings table");
        for (auto i = static_cast<std::uint32_t>(ledger.SettingsSize()); i < kWpdAgentV3SettingsLedgerCapacity; ++i) {
            Check(ledger.Remember(Press::CameraSettings, PressId(0x700000U + i)) == Outcome::Fresh, "fill the settings table");
        }
        press.press_id = PressId(2);
        Check(WpdAgentV3JudgePress(press, ledger, aliases, allowed).rejection == Rejection::PressIdTableFull,
            "a full settings table refuses a settings press");
        capture.press_id = PressId(3);
        Check(!WpdAgentV3JudgePress(capture, ledger, aliases, allowed).rejection, "a full settings table does not refuse a capture");
        // Only the four codes of the press: another code is an Agent failure, not a refusal the client must read.
        press.press_id = PressId(4);
        Check(WpdAgentV3JudgePress(press, ledger, aliases, [] { return std::optional<Code>(Code::CameraHold); }).rejection ==
            Rejection::PressIdTableFull, "the table is checked before the session");
        WpdAgentV3PressLedger fresh;
        Check(WpdAgentV3JudgePress(press, fresh, aliases, [] { return std::optional<Code>(Code::CameraHold); }).rejection ==
            Rejection::AgentFailure, "a code that is not one of the press is an Agent failure");
    }

    // The rules of the state: a sample broken in one place is refused by the reader, and the writer does not write it.
    const auto state_text = ReadFile(fixtures / "camera-settings-confirming.response.json");
    const auto read_state = ParseWpdAgentV3Response(state_text, Expectation::ForCameraSettings("wd-0901", aliases));
    Check(read_state.ok, "the confirming sample is read", read_state.violation);
    const auto broken = [&](const char* name, const std::function<void(JsonValue&)>& change) {
        auto json = Parse(state_text);
        change(json);
        Check(!ParseWpdAgentV3Response(Write(json), Expectation::ForCameraSettings("wd-0901", aliases)).ok, "a broken state is refused", name);
    };
    const auto text_of = [](std::size_t bytes) {
        std::string text;
        while (text.size() + 3U <= bytes) text += "\xE3\x81\x82";
        text.append(bytes - text.size(), 'a');
        return Value(JsonKind::string, text);
    };
    broken("a step that is not known", [](JsonValue& json) { At(json, {"payload", "step"}) = Value(JsonKind::string, "sending"); });
    broken("busy while confirming", [](JsonValue& json) { At(json, {"payload", "busy"}) = Value(JsonKind::boolean, {}, true); });
    broken("confirming without its confirmation", [](JsonValue& json) {
        At(json, {"payload", "view", "confirmation"}) = Value(JsonKind::boolean, {}, false); });
    broken("controls out of order", [](JsonValue& json) { std::swap(At(json, {"payload", "controls", "0"}), At(json, {"payload", "controls", "1"})); });
    broken("seven controls", [](JsonValue& json) { At(json, {"payload", "controls"}).array.pop_back(); });
    broken("a control that is not known", [](JsonValue& json) {
        At(json, {"payload", "controls", "0", "control"}) = Value(JsonKind::string, "writeValue"); });
    broken("a value on a control", [](JsonValue& json) {
        At(json, {"payload", "controls", "0"}).object.emplace("value", Value(JsonKind::number, "200")); });
    broken("rows out of order", [](JsonValue& json) { std::swap(At(json, {"payload", "panel", "rows", "2"}), At(json, {"payload", "panel", "rows", "3"})); });
    broken("six rows", [](JsonValue& json) { At(json, {"payload", "panel", "rows"}).array.pop_back(); });
    broken("cells out of order", [](JsonValue& json) {
        std::swap(At(json, {"payload", "panel", "rows", "2", "cameras", "0"}), At(json, {"payload", "panel", "rows", "2", "cameras", "1"})); });
    broken("a third camera", [](JsonValue& json) {
        auto& cameras = At(json, {"payload", "panel", "rows", "2", "cameras"}).array;
        cameras.push_back(cameras.front()); });
    broken("a value on a pickable row", [](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "2", "cameras", "0", "value"}) = Value(JsonKind::string, "200"); });
    broken("a drop-down on a read-only row", [](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "0", "cameras", "0", "selected"}) = Value(JsonKind::number, "0"); });
    broken("same-as-A on a read-only row", [&](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "0", "sameAsA"}) = At(json, {"payload", "panel", "rows", "2", "sameAsA"}); });
    broken("a shown entry outside the list", [](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "2", "cameras", "0", "selected"}) = Value(JsonKind::number, "6"); });
    broken("an empty list", [](JsonValue& json) { At(json, {"payload", "panel", "rows", "2", "cameras", "0", "entries"}).array.clear(); });
    broken("a list longer than a camera can give", [](JsonValue& json) {
        auto& entries = At(json, {"payload", "panel", "rows", "2", "cameras", "0", "entries"}).array;
        while (entries.size() <= kWpdAgentV3CameraSettingsMaxEntries) entries.push_back(entries.front()); });
    broken("a value behind an entry", [](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "2", "cameras", "0", "entries", "0"}).object.emplace("value", Value(JsonKind::number, "64")); });
    broken("a difference that is not a mark", [](JsonValue& json) {
        At(json, {"payload", "panel", "rows", "2", "difference"}) = Value(JsonKind::string, "!="); });
    broken("a panel serial of 0", [](JsonValue& json) { At(json, {"payload", "panel", "serial"}) = Value(JsonKind::number, "0"); });
    broken("four column heads", [](JsonValue& json) { At(json, {"payload", "panel", "headers"}).array.pop_back(); });
    broken("a view serial of 0", [](JsonValue& json) { At(json, {"payload", "view", "serial"}) = Value(JsonKind::number, "0"); });
    broken("too many lines", [](JsonValue& json) {
        auto& lines = At(json, {"payload", "view", "lines"}).array;
        while (lines.size() <= kWpdAgentV3CameraSettingsMaxViewLines) lines.push_back(lines.front()); });
    broken("an empty offer", [](JsonValue& json) { At(json, {"payload", "offer"}) = Value(JsonKind::string, ""); });
    broken("a time in the notice", [](JsonValue& json) { At(json, {"payload", "notice"}) = Value(JsonKind::string, "12:30"); });
    broken("a path in a line", [](JsonValue& json) {
        At(json, {"payload", "view", "lines", "0"}) = Value(JsonKind::string, "C:/Users/a"); });
    broken("a time in the stop notice", [](JsonValue& json) { At(json, {"payload", "stopNotice"}) = Value(JsonKind::string, "12:30"); });
    broken("a stop notice that is not a string", [](JsonValue& json) { At(json, {"payload", "stopNotice"}) = Value(JsonKind::number, "1"); });
    broken("no stop notice field", [](JsonValue& json) { At(json, {"payload"}).object.erase("stopNotice"); });
    broken("a sentence of 513 bytes", [&](JsonValue& json) { At(json, {"payload", "notice"}) = text_of(513); });
    broken("a stop sentence of 513 bytes", [&](JsonValue& json) { At(json, {"payload", "stopNotice"}) = text_of(513); });
    {
        auto json = Parse(state_text);
        At(json, {"payload", "notice"}) = text_of(512);
        Check(ParseWpdAgentV3Response(Write(json), Expectation::ForCameraSettings("wd-0901", aliases)).ok, "a sentence of 512 bytes is read");
        At(json, {"payload", "stopNotice"}) = text_of(512);
        Check(ParseWpdAgentV3Response(Write(json), Expectation::ForCameraSettings("wd-0901", aliases)).ok,
            "a line and a stop sentence of 512 bytes each are read, one in each field");
        auto settings = std::get<WpdAgentV3CameraSettings>(read_state.response.payload);
        settings.notice = text_of(513).string;
        bool thrown = false;
        try {
            (void)BuildWpdAgentV3CameraSettingsResponse("wd-0901", settings, aliases);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, "the writer does not write a sentence of 513 bytes");
        settings = std::get<WpdAgentV3CameraSettings>(read_state.response.payload);
        settings.stop_notice = text_of(513).string;
        thrown = false;
        try {
            (void)BuildWpdAgentV3CameraSettingsResponse("wd-0901", settings, aliases);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, "the writer does not write a stop sentence of 513 bytes");
    }
    // The sample of the panel that opens with the capture held: the line and the stop sentence are two fields that both arrive whole
    // (575 bytes joined with a space, each alone under 512), and a state with none has the stop sentence empty.
    {
        const auto held = ParseWpdAgentV3Response(
            ReadFile(fixtures / "camera-settings-panel-opened-held.response.json"), Expectation::ForCameraSettings("wd-0901", aliases));
        Check(held.ok, "the held sample is read", held.violation);
        const auto& held_settings = std::get<WpdAgentV3CameraSettings>(held.response.payload);
        Check(held_settings.capture_held && !held_settings.notice.empty() && !held_settings.stop_notice.empty() &&
            held_settings.notice.size() <= 512U && held_settings.stop_notice.size() <= 512U &&
            held_settings.notice.size() + 1U + held_settings.stop_notice.size() == 575U,
            "the held sample carries the line and the stop sentence in two fields, 575 bytes joined");
        Check(std::get<WpdAgentV3CameraSettings>(read_state.response.payload).stop_notice.empty(), "a line without a stop sentence has the field empty");
    }
    // A sentence may name a camera (the panel's words do): the rule is the one of a hold, not of the display.
    Check(std::get<WpdAgentV3CameraSettings>(read_state.response.payload).panel->headers[1].starts_with("CAM-A"),
        "the column head names the camera");
}

// The seam view (optional, #351, #418): the samples of the section `seamView` of the index, read and written back byte for byte;
// the operation has no payload; an Agent without it refuses it as an operation it does not know; the reader holds the answer to the
// ranges and the order of the document, and the writer does not write what the reader would refuse; the fixed tables of v3 and the
// refusal codes do not change, and the operation has no press.
void CheckSeamView(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("seamView").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::SeamView) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::SeamView), "seam view index names");
    Check(std::ranges::equal(Strings(section.at("slots")), kWpdAgentV3SeamCropSlotNames), "seam view index slots");
    const auto& limits = section.at("limits").object;
    Check(limits.at("maxDimension").string == std::to_string(kWpdAgentV3SeamViewMaxDimension) &&
        limits.at("cropCount").string == std::to_string(kWpdAgentV3SeamViewCropCount), "seam view index limits");

    // The fixed tables, the refusal codes and the counts of the cases are the ones before: the operation has no press and no code.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U &&
        kWpdAgentV3OperationNames[7] == "seamView" && WpdAgentV3OperationName(Operation::CameraSettings) == "cameraSettings" &&
        WpdAgentV3OperationName(Operation::SeamView) == "seamView", "the seam view is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("seam-view", 0) != 0U, "the seam view samples are not among the cases", item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("SeamView") == std::string::npos && hello.find("seamView") == std::string::npos, "hello does not name the seam view");
    Check(WpdAgentV3SeamCropSlotName(WpdAgentV3SeamCropSlot::Top) == "top" &&
        WpdAgentV3SeamCropSlotFromName("bottom") == WpdAgentV3SeamCropSlot::Bottom && !WpdAgentV3SeamCropSlotFromName("Top") &&
        !WpdAgentV3SeamCropSlotFromName("") && WpdAgentV3SeamCropSlotName(static_cast<WpdAgentV3SeamCropSlot>(3)).empty(),
        "the slot names read back and a spelling is exact");

    std::size_t accepts = 0, refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            const bool offered = fields.at("offered").boolean;
            const bool accept = fields.at("kind").string == "accept";
            (accept ? accepts : refusals) += 1;
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, offered);
            const auto compact_answer = Compact(answer);
            if (!parsed.ok) {
                Check(!accept, id, "an accepted request is read");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request_id));
                Check(received.ok && !received.response.success && received.response.result_code == fields.at("resultCode").string,
                    id, "the refusal is read");
                continue;
            }
            Check(accept, id, "a refused request is not read");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            Check(parsed.request.operation == Operation::SeamView, id, "request operation");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.result_code == fields.at("resultCode").string, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts == 3U && refusals == 2U, "seam view fixture case counts");

    // The operation: no field, and an Agent without it does not know it. The other optional parts do not open it, and it does not
    // open them.
    WpdAgentV3Request query;
    query.request_id = "wd-7301";
    query.operation = Operation::SeamView;
    const auto query_json = BuildWpdAgentV3Request(query);
    Check(query_json.ends_with(R"("operation":"seamView","payload":{}})"), "the seam view query has an empty payload");
    Check(ParseWpdAgentV3Request(query_json, aliases).rejection == Rejection::UnsupportedOperation &&
        ParseWpdAgentV3Request(query_json, aliases, true, true, false).rejection == Rejection::UnsupportedOperation,
        "an Agent without the seam view refuses the query");
    Check(ParseWpdAgentV3Request(query_json, aliases, false, false, true).ok, "an Agent with the seam view reads the query");
    WpdAgentV3Request settings_query;
    settings_query.request_id = "wd-7302";
    settings_query.operation = Operation::CameraSettings;
    Check(ParseWpdAgentV3Request(BuildWpdAgentV3Request(settings_query), aliases, false, false, true).rejection ==
        Rejection::UnsupportedOperation, "the seam view does not open the camera settings");
    for (const char* extra : {"cameraAlias", "runId", "value"}) {
        auto json = Parse(query_json);
        At(json, {"payload"}).object.emplace(extra, Value(JsonKind::string, "x"));
        Check(ParseWpdAgentV3Request(Write(json), aliases, false, false, true).rejection == Rejection::UnexpectedField, extra);
    }
    Check(ParseWpdAgentV3Request(R"({"schemaVersion":"a0.camera-agent.wpd-dual.v3","simulation":false,"marker":"WpdDual","requestId":"wd-7303","operation":"SeamView","payload":{}})",
        aliases, false, false, true).rejection == Rejection::UnsupportedOperation, "the operation name is exact");

    // The refusals the reader reads for this operation: those of the request's form and UnsupportedOperation, not another's.
    const auto query_expectation = Expectation::ForSeamView(query.request_id);
    for (const auto refusal : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(refusal, query.request_id), query_expectation).ok,
            "the seam view reader reads a refusal of the request's form");
    }
    for (const auto refusal : {Rejection::UnknownPress, Rejection::UnknownCameraAlias, Rejection::PressAlreadySeen,
             Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable, Rejection::UnknownDirection}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(refusal, query.request_id), query_expectation).ok,
            "the seam view reader refuses a refusal of another operation");
    }
    Check(!ParseWpdAgentV3Response(ReadFile(fixtures / "seam-view-available.response.json"),
        Expectation::ForCameraSettings("wd-0901", aliases)).ok, "a seam view answer is not an answer to the settings");
    Check(!ParseWpdAgentV3Response(ReadFile(fixtures / "camera-settings-confirming.response.json"),
        Expectation::ForSeamView("wd-0901")).ok, "a settings answer is not an answer to the seam view");
    Check(!ParseWpdAgentV3Response(ReadFile(fixtures / "seam-view-available.response.json"),
        Expectation::ForSeamView("wd-0902")).ok, "the answer carries the id of the request");

    // The rules of the answer: a sample broken in one place is refused by the reader.
    const std::array<std::string, 3> samples{"seam-view-available.response.json", "seam-view-unavailable.response.json",
        "seam-view-absent.response.json"};
    const auto available = ReadFile(fixtures / samples[0]);
    const auto unavailable = ReadFile(fixtures / samples[1]);
    const auto absent = ReadFile(fixtures / samples[2]);
    const auto read_available = ParseWpdAgentV3Response(available, Expectation::ForSeamView("wd-0901"));
    Check(read_available.ok, "the available sample is read", read_available.violation);
    const auto broken = [&](const std::string& text, const char* name, const std::function<void(JsonValue&)>& change) {
        auto json = Parse(text);
        change(json);
        Check(!ParseWpdAgentV3Response(Write(json), Expectation::ForSeamView("wd-0901")).ok, "a broken answer is refused", name);
    };
    const auto text_of = [](std::size_t bytes) {
        std::string text;
        while (text.size() + 3U <= bytes) text += "\xE3\x81\x82";
        text.append(bytes - text.size(), 'a');
        return Value(JsonKind::string, text);
    };
    const auto number = [](const char* lexeme) { return Value(JsonKind::number, lexeme); };
    const auto word = [](const char* text) { return Value(JsonKind::string, text); };
    // The unconfirmed sentence (ADR-0050 (b)): the one the live composite band and the capture result say, first in the summary.
    const std::string unconfirmed = capture_stage_text::AgentUnconfirmedRowText();
    const auto number_at = [&](const char* name, std::initializer_list<std::string_view> path, const char* lexeme) {
        broken(available, name, [&](JsonValue& json) { At(json, path) = number(lexeme); });
    };

    // The fields of the answer: exactly the documented ones, each of its type.
    broken(available, "present as text", [&](JsonValue& json) { At(json, {"payload", "present"}) = word("true"); });
    broken(available, "an extra field", [&](JsonValue& json) { At(json, {"payload"}).object.emplace("extra", number("1")); });
    broken(available, "a field of the settings", [&](JsonValue& json) { At(json, {"payload"}).object.emplace("notice", word("x")); });
    for (const char* key : {"runId", "jpegSha256", "width", "height", "seam", "cell", "title", "help", "summary", "lines", "labels", "notices"}) {
        broken(available, key, [&](JsonValue& json) { At(json, {"payload"}).object.erase(key); });
    }
    broken(absent, "a picture field after present false", [&](JsonValue& json) { At(json, {"payload"}).object.emplace("runId", word("run-1-1")); });
    broken(absent, "present false and nothing else is the only absent form", [&](JsonValue& json) { At(json, {"payload", "present"}) = Value(JsonKind::boolean, {}, true); });
    Check(ParseWpdAgentV3Response(absent, Expectation::ForSeamView("wd-0901")).ok &&
        !std::get<WpdAgentV3SeamView>(ParseWpdAgentV3Response(absent, Expectation::ForSeamView("wd-0901")).response.payload).present,
        "an answer without a picture is read as absent");

    // The picture's identity and size.
    broken(available, "a run id without its second part", [&](JsonValue& json) { At(json, {"payload", "runId"}) = word("run-1"); });
    broken(available, "a run id of another form", [&](JsonValue& json) { At(json, {"payload", "runId"}) = word("11-1"); });
    broken(available, "a digest of 63 characters", [&](JsonValue& json) { At(json, {"payload", "jpegSha256"}) = word(std::string(63, 'a').c_str()); });
    broken(available, "a digest that is not hexadecimal", [&](JsonValue& json) { At(json, {"payload", "jpegSha256"}) = word(std::string(64, 'g').c_str()); });
    number_at("a width of 0", {"payload", "width"}, "0");
    number_at("a width past the limit", {"payload", "width"}, "65536");
    number_at("a fraction width", {"payload", "width"}, "2400.5");
    number_at("a negative width", {"payload", "width"}, "-1");
    number_at("a height of 0", {"payload", "height"}, "0");
    number_at("a height past the limit", {"payload", "height"}, "65536");
    broken(available, "a width as text", [&](JsonValue& json) { At(json, {"payload", "width"}) = word("2400"); });
    for (const char* label : {"width", "height"}) {
        number_at(label, {"payload", "cell", label}, "0");
        number_at(label, {"payload", "cell", label}, "65536");
    }
    number_at("a gap past the limit", {"payload", "cell", "gap"}, "65536");
    broken(available, "a cell field that is missing", [&](JsonValue& json) { At(json, {"payload", "cell"}).object.erase("gap"); });
    {
        auto json = Parse(available);
        At(json, {"payload", "cell", "gap"}) = number("0");
        Check(ParseWpdAgentV3Response(Write(json), Expectation::ForSeamView("wd-0901")).ok, "a gap of 0 is read");
        At(json, {"payload", "width"}) = number("65535");
        At(json, {"payload", "height"}) = number("65535");
        Check(ParseWpdAgentV3Response(Write(json), Expectation::ForSeamView("wd-0901")).ok, "a picture of the largest side is read");
    }

    // The seam: its column, its point and its three crops, inside the picture and in order.
    number_at("a column at the width", {"payload", "seam", "column"}, "2400");
    number_at("a negative column", {"payload", "seam", "column"}, "-1");
    for (const char* lexeme : {"-1.5", "1234567890.5", "0.1234567"}) {
        number_at(lexeme, {"payload", "seam", "point", "x"}, lexeme);
    }
    broken(available, "a point that is text", [&](JsonValue& json) { At(json, {"payload", "seam", "point", "y"}) = word("900.0"); });
    broken(available, "a point with a third coordinate", [&](JsonValue& json) { At(json, {"payload", "seam", "point"}).object.emplace("z", number("0")); });
    broken(available, "two crops", [&](JsonValue& json) { At(json, {"payload", "seam", "crops"}).array.pop_back(); });
    broken(available, "four crops", [&](JsonValue& json) {
        auto& crops = At(json, {"payload", "seam", "crops"}).array;
        crops.push_back(crops.front()); });
    broken(available, "crops out of order", [&](JsonValue& json) {
        std::swap(At(json, {"payload", "seam", "crops", "0"}), At(json, {"payload", "seam", "crops", "1"})); });
    broken(available, "a slot that is not known", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0", "slot"}) = word("left"); });
    broken(available, "a slot in another case", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0", "slot"}) = word("Top"); });
    number_at("a crop past the right edge", {"payload", "seam", "crops", "0", "left"}, "2000");
    number_at("a crop past the bottom edge", {"payload", "seam", "crops", "2", "top"}, "1500");
    number_at("a crop of width 0", {"payload", "seam", "crops", "1", "width"}, "0");
    number_at("a crop of height 0", {"payload", "seam", "crops", "1", "height"}, "0");
    number_at("a crop wider than the picture", {"payload", "seam", "crops", "1", "width"}, "2401");
    number_at("a seam index at the crop width", {"payload", "seam", "crops", "0", "seamIndex"}, "481");
    number_at("a negative seam index", {"payload", "seam", "crops", "0", "seamIndex"}, "-1");
    broken(available, "a crop with a value", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0"}).object.emplace("value", number("1")); });
    broken(available, "a crop label that is empty", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0", "label"}) = word(""); });
    broken(available, "a time in a crop label", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0", "label"}) = word("12:30"); });
    broken(available, "a camera in a crop label", [&](JsonValue& json) { At(json, {"payload", "seam", "crops", "0", "label"}) = word("CAM-A top"); });
    broken(available, "a reason on an available seam", [&](JsonValue& json) { At(json, {"payload", "seam"}).object.emplace("reason", word("x")); });
    broken(available, "an available seam without crops", [&](JsonValue& json) { At(json, {"payload", "seam"}).object.erase("crops"); });
    broken(available, "the seam is not an object", [&](JsonValue& json) { At(json, {"payload", "seam"}) = Value(JsonKind::null_value); });
    broken(unavailable, "an unavailable seam without its reason", [&](JsonValue& json) { At(json, {"payload", "seam", "reason"}) = word(""); });
    broken(unavailable, "an unavailable seam with a column", [&](JsonValue& json) { At(json, {"payload", "seam"}).object.emplace("column", number("5")); });
    broken(unavailable, "an unavailable seam with crops", [&](JsonValue& json) { At(json, {"payload", "seam"}).object.emplace("crops", Value(JsonKind::array)); });
    broken(unavailable, "an unavailable seam with a reason that is not text", [&](JsonValue& json) { At(json, {"payload", "seam", "reason"}) = number("1"); });
    broken(unavailable, "an unavailable seam without its availability", [&](JsonValue& json) { At(json, {"payload", "seam"}).object.erase("available"); });
    {
        const auto read_unavailable = ParseWpdAgentV3Response(unavailable, Expectation::ForSeamView("wd-0901"));
        Check(read_unavailable.ok, "the unavailable sample is read", read_unavailable.violation);
        const auto& view = std::get<WpdAgentV3SeamView>(read_unavailable.response.payload);
        Check(view.present && !view.seam.available && !view.seam.reason.empty() && view.seam.crops.empty() && view.width == 2400U,
            "an unavailable seam keeps the picture and its words");
    }

    // The sentences: the rules of a display sentence, the limits of the lists and of one sentence.
    broken(available, "a path in the title", [&](JsonValue& json) { At(json, {"payload", "title"}) = word("C:/Users/a"); });
    broken(available, "an empty title", [&](JsonValue& json) { At(json, {"payload", "title"}) = word(""); });
    broken(available, "a title of 513 bytes", [&](JsonValue& json) { At(json, {"payload", "title"}) = text_of(513); });
    broken(available, "a camera in the title", [&](JsonValue& json) { At(json, {"payload", "title"}) = word("CAM-B"); });
    for (const char* list : {"help", "summary", "lines"}) {
        broken(available, list, [&](JsonValue& json) {
            auto& values = At(json, {"payload", list}).array;
            while (values.size() <= kWpdAgentV3MaxRows) values.push_back(Value(JsonKind::string, "x")); });
        broken(available, list, [&](JsonValue& json) { At(json, {"payload", list}).array.push_back(number("1")); });
    }
    broken(available, "an empty help line", [&](JsonValue& json) { At(json, {"payload", "help", "0"}) = word(""); });
    broken(available, "an empty summary line", [&](JsonValue& json) { At(json, {"payload", "summary", "0"}) = word(""); });
    // The first line of the summary is the unconfirmed sentence, in the answer that can show the seam and in the one that cannot.
    for (const auto* sample_text : {&available, &unavailable}) {
        const auto first = Parse(*sample_text);
        const auto& lines = first.object.at("payload").object.at("summary").array;
        Check(lines.size() == 2U && lines[0].string == unconfirmed, "a seam view sample says the unconfirmed sentence first", lines.empty() ? "" : lines[0].string);
        broken(*sample_text, "no summary line", [&](JsonValue& json) { At(json, {"payload", "summary"}).array.clear(); });
        broken(*sample_text, "a summary without the unconfirmed sentence", [&](JsonValue& json) { At(json, {"payload", "summary"}).array.erase(At(json, {"payload", "summary"}).array.begin()); });
        broken(*sample_text, "the unconfirmed sentence in the second line", [&](JsonValue& json) {
            std::swap(At(json, {"payload", "summary", "0"}), At(json, {"payload", "summary", "1"})); });
        broken(*sample_text, "another sentence first", [&](JsonValue& json) { At(json, {"payload", "summary", "0"}) = word("x"); });
        broken(*sample_text, "the unconfirmed sentence with a word added", [&](JsonValue& json) {
            At(json, {"payload", "summary", "0"}) = Value(JsonKind::string, unconfirmed + "x"); });
        broken(*sample_text, "the unconfirmed sentence with the wide space made narrow", [&](JsonValue& json) {
            auto text = unconfirmed;
            const std::string wide = "\xE3\x80\x80";
            const auto wide_at = text.find(wide);
            Check(wide_at != std::string::npos, "the unconfirmed sentence has a wide space to make narrow");
            if (wide_at != std::string::npos) text.replace(wide_at, wide.size(), " ");
            At(json, {"payload", "summary", "0"}) = Value(JsonKind::string, text); });
    }
    broken(available, "a time in a numbers line", [&](JsonValue& json) { At(json, {"payload", "lines", "0"}) = word("12:30"); });
    broken(available, "a camera in a numbers line", [&](JsonValue& json) { At(json, {"payload", "lines", "0"}) = word("CAM-A"); });
    broken(available, "a numbers line of 513 bytes", [&](JsonValue& json) { At(json, {"payload", "lines", "0"}) = text_of(513); });
    broken(available, "the lines are not a list", [&](JsonValue& json) { At(json, {"payload", "lines"}) = word("x"); });
    broken(available, "the help is null", [&](JsonValue& json) { At(json, {"payload", "help"}) = Value(JsonKind::null_value); });
    for (const char* key : {"open", "fit", "actual", "twice", "toSeam", "seamShow", "seamHide", "crops", "cropsBack"}) {
        broken(available, key, [&](JsonValue& json) { At(json, {"payload", "labels"}).object.erase(key); });
        broken(available, key, [&](JsonValue& json) { At(json, {"payload", "labels", key}) = word(""); });
    }
    broken(available, "a label under another name", [&](JsonValue& json) {
        auto& labels = At(json, {"payload", "labels"}).object;
        labels.erase("twice");
        labels.emplace("double", word("200%")); });
    broken(available, "a label that is text of 513 bytes", [&](JsonValue& json) { At(json, {"payload", "labels", "fit"}) = text_of(513); });
    for (const char* key : {"initial", "seamShown", "seamHidden", "cropsShown", "cropsBack", "cropsUnavailable"}) {
        broken(available, key, [&](JsonValue& json) { At(json, {"payload", "notices"}).object.erase(key); });
        broken(available, key, [&](JsonValue& json) { At(json, {"payload", "notices", key}) = word(""); });
    }
    broken(available, "a notice that is not text", [&](JsonValue& json) { At(json, {"payload", "notices", "initial"}) = number("1"); });
    broken(available, "a notice with a date", [&](JsonValue& json) { At(json, {"payload", "notices", "initial"}) = word("2026/12/07 saved"); });
    {
        // The limits are inclusive: a sentence of 512 bytes and a list of 16 are read, an empty line of the numbers panel is a line.
        auto json = Parse(available);
        At(json, {"payload", "title"}) = text_of(512);
        At(json, {"payload", "labels", "fit"}) = text_of(512);
        At(json, {"payload", "notices", "initial"}) = text_of(512);
        At(json, {"payload", "seam", "crops", "0", "label"}) = text_of(512);
        for (const char* list : {"help", "summary", "lines"}) {
            auto& values = At(json, {"payload", list}).array;
            values.clear();
            while (values.size() < kWpdAgentV3MaxRows) values.push_back(text_of(512));
        }
        // The first line of the summary is the one sentence that is fixed; the other fifteen are of the largest size.
        At(json, {"payload", "summary", "0"}) = Value(JsonKind::string, unconfirmed);
        At(json, {"payload", "lines", "3"}) = word("");
        const auto largest = ParseWpdAgentV3Response(Write(json), Expectation::ForSeamView("wd-0901"));
        Check(largest.ok, "the largest sentences and lists are read", largest.violation);
        if (largest.ok) {
            const auto& view = std::get<WpdAgentV3SeamView>(largest.response.payload);
            const auto written = BuildWpdAgentV3SeamViewResponse("wd-0901", view);
            const auto again = ParseWpdAgentV3Response(written, Expectation::ForSeamView("wd-0901"));
            Check(again.ok && BuildWpdAgentV3SeamViewResponse("wd-0901", std::get<WpdAgentV3SeamView>(again.response.payload)) == written,
                "the largest answer is read back from what the writer wrote");
            Check(written.size() <= kWpdAgentMaxResponseBytes && written.size() < 64U * 1024U, "the largest answer is far under the limit");
            Check(view.help.size() == kWpdAgentV3MaxRows && view.lines.size() == kWpdAgentV3MaxRows && view.lines[3].empty(),
                "the lists are of the largest size and an empty line is a line");
        }
    }

    // The writer holds to the same rules: it throws for what the reader would refuse, and writes the sample it read back.
    const auto& sample = std::get<WpdAgentV3SeamView>(read_available.response.payload);
    const auto throws = [&](const char* name, const std::function<void(WpdAgentV3SeamView&)>& change) {
        auto view = sample;
        change(view);
        bool thrown = false;
        try {
            (void)BuildWpdAgentV3SeamViewResponse("wd-0901", view);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, "the writer does not write a broken answer", name);
    };
    Check(BuildWpdAgentV3SeamViewResponse("wd-0901", sample) == Compact(available), "the writer writes the available sample");
    throws("a title of 513 bytes", [&](WpdAgentV3SeamView& view) { view.title = text_of(513).string; });
    throws("a numbers line of 513 bytes", [&](WpdAgentV3SeamView& view) { view.lines[0] = text_of(513).string; });
    throws("two crops", [&](WpdAgentV3SeamView& view) { view.seam.crops.pop_back(); });
    throws("crops out of order", [&](WpdAgentV3SeamView& view) { std::swap(view.seam.crops[0], view.seam.crops[2]); });
    throws("a crop outside the picture", [&](WpdAgentV3SeamView& view) { view.seam.crops[1].left = view.width; });
    throws("a seam index outside the crop", [&](WpdAgentV3SeamView& view) { view.seam.crops[1].seam_index = view.seam.crops[1].width; });
    throws("a point that is not a measure", [&](WpdAgentV3SeamView& view) { view.seam.point.x.lexeme = "-1"; });
    throws("a point that is empty", [&](WpdAgentV3SeamView& view) { view.seam.point.y.lexeme.clear(); });
    throws("a column outside the picture", [&](WpdAgentV3SeamView& view) { view.seam.column = view.width; });
    throws("an available seam with a reason", [&](WpdAgentV3SeamView& view) { view.seam.reason = "x"; });
    throws("an unavailable seam without a reason", [&](WpdAgentV3SeamView& view) {
        view.seam.available = false;
        view.seam.crops.clear();
        view.seam.column = 0;
        view.seam.point = {};
    });
    throws("an unavailable seam with crops", [&](WpdAgentV3SeamView& view) {
        view.seam.available = false;
        view.seam.reason = "x";
    });
    throws("a run id of another form", [&](WpdAgentV3SeamView& view) { view.run_id = "run-1"; });
    throws("a digest of another form", [&](WpdAgentV3SeamView& view) { view.jpeg_sha256.pop_back(); });
    throws("a width of 0", [&](WpdAgentV3SeamView& view) { view.width = 0; });
    throws("a picture past the limit", [&](WpdAgentV3SeamView& view) { view.height = kWpdAgentV3SeamViewMaxDimension + 1U; });
    throws("a cell of width 0", [&](WpdAgentV3SeamView& view) { view.cell.width = 0; });
    throws("seventeen help lines", [&](WpdAgentV3SeamView& view) { view.help.assign(kWpdAgentV3MaxRows + 1U, "x"); });
    throws("no summary line", [&](WpdAgentV3SeamView& view) { view.summary.clear(); });
    throws("a summary without the unconfirmed sentence", [&](WpdAgentV3SeamView& view) { view.summary.erase(view.summary.begin()); });
    throws("the unconfirmed sentence in the second line", [&](WpdAgentV3SeamView& view) { std::swap(view.summary[0], view.summary[1]); });
    throws("another sentence first", [&](WpdAgentV3SeamView& view) { view.summary[0] = "x"; });
    {
        // An answer that cannot show the seam says the sentence as well: the writer writes it back as it is, and refuses it without the sentence.
        const auto read_plain = ParseWpdAgentV3Response(unavailable, Expectation::ForSeamView("wd-0901"));
        auto plain = read_plain.ok ? std::get<WpdAgentV3SeamView>(read_plain.response.payload) : WpdAgentV3SeamView{};
        Check(read_plain.ok && BuildWpdAgentV3SeamViewResponse("wd-0901", plain) == Compact(unavailable), "the writer writes the unavailable sample");
        if (!plain.summary.empty()) plain.summary.erase(plain.summary.begin());
        bool thrown = false;
        try {
            (void)BuildWpdAgentV3SeamViewResponse("wd-0901", plain);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, "the writer does not write an unavailable seam without the unconfirmed sentence");
    }
    throws("an empty button word", [&](WpdAgentV3SeamView& view) { view.labels.to_seam.clear(); });
    throws("an empty notice", [&](WpdAgentV3SeamView& view) { view.notices.crops_back.clear(); });
    {
        auto view = sample;
        view.present = false;
        Check(BuildWpdAgentV3SeamViewResponse("wd-0901", view) == Compact(absent),
            "an answer without a picture is the one field, whatever else the value holds");
        view = WpdAgentV3SeamView{};
        Check(BuildWpdAgentV3SeamViewResponse("wd-0901", view) == Compact(absent), "the empty value is the answer without a picture");
        bool thrown = false;
        try {
            (void)BuildWpdAgentV3SeamViewResponse("not an id", view);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, "the writer does not write an answer for a request id that is not one");
    }
}

// The warning codes are the 25 codes of the registration record and the code of the deadline: 26 names, each name once and in the
// order of the enum, and the limit of warnings of one result is the number of codes. The first ten keep their place.
void CheckWarningCodes() {
    constexpr std::size_t count = kWpdAgentV3WarningCodeNames.size();
    Check(count == 26U && kWpdAgentV3MaxWarnings == count, "the limit of warnings is the number of codes");
    Check(static_cast<std::size_t>(WpdAgentV3WarningCode::SeamUnusedRowsBeyond) + 1U == count &&
        WpdAgentV3WarningCodeName(WpdAgentV3WarningCode::SeamUnusedRowsBeyond) == "seam-unused-rows-beyond",
        "the last code of the enum is the last name");
    constexpr std::array<std::string_view, 10> first_ten{"seam-displacement", "seam-dx-unmeasured", "seam-unmeasurable",
        "placement-unverified", "placement-mismatch", "gate-configuration", "gate-not-run", "geometry-level", "time-budget",
        "capture-deadline"};
    for (std::size_t i = 0; i < first_ten.size(); ++i) {
        Check(kWpdAgentV3WarningCodeNames[i] == first_ten[i], "a warning code of the first ten keeps its place", first_ten[i]);
    }
    std::set<std::string_view> seen;
    for (std::size_t i = 0; i < count; ++i) {
        const auto code = static_cast<WpdAgentV3WarningCode>(i);
        const auto name = WpdAgentV3WarningCodeName(code);
        Check(!name.empty() && WpdAgentV3WarningCodeFromName(name) == code && seen.insert(name).second,
            "a warning code has its own spelling that reads back", name);
    }
    Check(WpdAgentV3WarningCodeName(static_cast<WpdAgentV3WarningCode>(count)).empty() &&
        !WpdAgentV3WarningCodeFromName("seam-wobble") && !WpdAgentV3WarningCodeFromName("Camera-Tilt"),
        "no code past the last, and a spelling is exact");
}

// ---------------------------------------------------------------------------
// The one-button recalibration (optional, #351, #439): the frame of the three optional parts, the Recalibration press and the
// answer to `calibration`. The expectations come from the document, not from fixtures.
// ---------------------------------------------------------------------------

using RecalAction = WpdAgentV3RecalibrationAction;
using CalPhase = WpdAgentV3CalibrationPhase;

struct RecalCase {
    std::string_view name;
    RecalAction action;
    // The fields the action carries besides press, pressId and action.
    bool flow;
    bool outcome;
};

// The nine actions in the order and the spelling of the document, with the fields of each.
std::vector<RecalCase> RecalCases() {
    return {
        {"open", RecalAction::Open, false, false},
        {"shootMat", RecalAction::ShootMat, true, false},
        {"shootDrawing", RecalAction::ShootDrawing, true, false},
        {"abort", RecalAction::Abort, true, false},
        {"use", RecalAction::Use, true, true},
        {"useUnchecked", RecalAction::UseUnchecked, true, true},
        {"retake", RecalAction::Retake, true, true},
        {"quit", RecalAction::Quit, true, true},
        {"leave", RecalAction::Leave, true, false},
    };
}

bool CalThrows(const std::function<void()>& work) {
    try {
        work();
    } catch (...) {
        return true;
    }
    return false;
}

// A request of `operation` whose payload is `payload` as it is.
std::string RecalOperationRequest(std::string_view operation, std::string_view payload, std::string_view request_id = "wd-8001") {
    std::string text = "{\"schemaVersion\":\"" + std::string(kWpdAgentV3SchemaVersion) + "\",\"simulation\":false,\"marker\":\"" +
                       std::string(kWpdAgentMarker) + "\",\"requestId\":\"" + std::string(request_id) + "\",\"operation\":\"" +
                       std::string(operation) + "\",\"payload\":" + std::string(payload) + "}";
    return text;
}

// A press whose fields follow the press name and id as they are (the caller says what to leave out or add).
std::string RecalPressRequest(std::string_view press, std::string_view press_id, std::string_view more_fields = {}) {
    return RecalOperationRequest("press",
        "{\"press\":\"" + std::string(press) + "\",\"pressId\":\"" + std::string(press_id) + "\"" + std::string(more_fields) + "}");
}

std::string RecalFields(const RecalCase& item, std::uint32_t flow = 481259U, std::uint32_t outcome = 733140U) {
    std::string fields = ",\"action\":\"" + std::string(item.name) + "\"";
    if (item.flow) fields += ",\"seenFlowSerial\":" + std::to_string(flow);
    if (item.outcome) fields += ",\"seenOutcomeId\":" + std::to_string(outcome);
    return fields;
}

std::optional<Rejection> RecalRefusal(const std::string& request, const std::vector<std::string>& aliases) {
    const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, WpdAgentV3OptionalParts{.calibration = true});
    if (parsed.ok) return std::nullopt;
    return parsed.rejection;
}

void CheckOptionalPartsFrame(const std::vector<std::string>& aliases) {
    // The names: the three new operations follow the seam view, the three new presses follow the camera settings.
    Check(WpdAgentV3OperationName(Operation::AfArea) == "afArea" && WpdAgentV3OperationName(Operation::Calibration) == "calibration" &&
        WpdAgentV3OperationName(Operation::OneCameraCapture) == "oneCameraCapture", "the new operation names");
    Check(WpdAgentV3OperationFromName("afArea") == Operation::AfArea && WpdAgentV3OperationFromName("calibration") == Operation::Calibration &&
        WpdAgentV3OperationFromName("oneCameraCapture") == Operation::OneCameraCapture, "the new operation names read back");
    Check(!WpdAgentV3OperationFromName("Calibration") && !WpdAgentV3OperationFromName("AfArea") &&
        !WpdAgentV3OperationFromName("onecameracapture"), "an operation name is exact");
    Check(WpdAgentV3SuccessCode(Operation::Calibration) == "Calibration" && kWpdAgentV3ResultCalibration == "Calibration",
        "the answer to calibration is named Calibration");
    Check(WpdAgentV3PressName(Press::MoveAfArea) == "MoveAfArea" && WpdAgentV3PressName(Press::Recalibration) == "Recalibration" &&
        WpdAgentV3PressName(Press::CaptureOne) == "CaptureOne", "the new press names");
    Check(WpdAgentV3PressFromName("MoveAfArea") == Press::MoveAfArea && WpdAgentV3PressFromName("Recalibration") == Press::Recalibration &&
        WpdAgentV3PressFromName("CaptureOne") == Press::CaptureOne && !WpdAgentV3PressFromName("recalibration") &&
        !WpdAgentV3PressFromName("moveAfArea"), "the new press names read back and are exact");

    // They are outside the fixed press table of hello, and the 17 refusal codes are not added to.
    for (const std::string_view name : {"MoveAfArea", "Recalibration", "CaptureOne"}) {
        Check(std::ranges::find(kWpdAgentV3PressNames, name) == kWpdAgentV3PressNames.end(),
            "a new press is not in the fixed press table", name);
    }
    Check(kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the press table and the codes keep their size");
    Check(std::ranges::equal(WpdAgentV3PressCodesOf(Press::Recalibration), WpdAgentV3PressCodesOf(Press::CapturePair)) &&
        std::ranges::equal(WpdAgentV3PressCodesOf(Press::CaptureOne), WpdAgentV3PressCodesOf(Press::CapturePair)) &&
        WpdAgentV3PressCodesOf(Press::Recalibration).size() == 7U,
        "Recalibration and CaptureOne are refused with the seven codes of CapturePair");
    Check(std::ranges::equal(WpdAgentV3PressCodesOf(Press::MoveAfArea), WpdAgentV3PressCodesOf(Press::AutoFocus)),
        "MoveAfArea is refused with the codes of the focus presses");

    // An Agent that does not offer a part refuses its operation as UnsupportedOperation and its press as UnknownPress, and one part
    // does not open another.
    const std::string id = PressId(41);
    const WpdAgentV3OptionalParts only_af{.af_area = true};
    const WpdAgentV3OptionalParts only_calibration{.calibration = true};
    const WpdAgentV3OptionalParts only_one_camera{.one_camera_capture = true};
    const std::array<std::pair<std::string_view, WpdAgentV3OptionalParts>, 3> operations{{
        {"afArea", only_af}, {"calibration", only_calibration}, {"oneCameraCapture", only_one_camera}}};
    for (const auto& [name, offered] : operations) {
        const auto request = RecalOperationRequest(name, "{}");
        const auto refused = ParseWpdAgentV3Request(request, aliases);
        Check(!refused.ok && refused.rejection == Rejection::UnsupportedOperation && refused.request_id == "wd-8001",
            "an operation that is not offered is refused", name);
        const auto flags_only = ParseWpdAgentV3Request(request, aliases, true, true, true);
        Check(!flags_only.ok && flags_only.rejection == Rejection::UnsupportedOperation,
            "the other optional parts do not open it", name);
        for (const auto& other : operations) {
            if (other.first == name) continue;
            const auto wrong = ParseWpdAgentV3Request(request, aliases, false, false, false, other.second);
            Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open it", name);
        }
        const auto accepted = ParseWpdAgentV3Request(request, aliases, false, false, false, offered);
        Check(accepted.ok && WpdAgentV3OperationName(accepted.request.operation) == name, "an operation that is offered is read", name);
        Check(accepted.ok && BuildWpdAgentV3Request(accepted.request) == request, "the operation round trips to the same bytes", name);
        const auto extra = ParseWpdAgentV3Request(
            RecalOperationRequest(name, "{\"x\":1}"), aliases, false, false, false, offered);
        Check(!extra.ok && extra.rejection == Rejection::UnexpectedField, "the operation has no field", name);
    }
    const auto camera_settings = ParseWpdAgentV3Request(RecalOperationRequest("cameraSettings", "{}"), aliases, false, false, false,
        WpdAgentV3OptionalParts{.af_area = true, .calibration = true, .one_camera_capture = true});
    Check(!camera_settings.ok && camera_settings.rejection == Rejection::UnsupportedOperation,
        "the new parts do not open the camera settings");

    const std::array<std::pair<std::string_view, WpdAgentV3OptionalParts>, 3> presses{{
        {"MoveAfArea", only_af}, {"Recalibration", only_calibration}, {"CaptureOne", only_one_camera}}};
    for (const auto& [name, offered] : presses) {
        static_cast<void>(offered);
        const auto request = RecalPressRequest(name, id, ",\"action\":\"open\"");
        const auto refused = ParseWpdAgentV3Request(request, aliases);
        Check(!refused.ok && refused.rejection == Rejection::UnknownPress, "a press that is not offered is refused", name);
        const auto flags_only = ParseWpdAgentV3Request(request, aliases, true, true, true);
        Check(!flags_only.ok && flags_only.rejection == Rejection::UnknownPress, "the other optional parts do not open it", name);
        for (const auto& other : presses) {
            if (other.first == name) continue;
            const auto wrong = ParseWpdAgentV3Request(request, aliases, false, false, false, other.second);
            Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "another part does not open it", name);
        }
    }

    // CaptureOne has its own fields since #351 (checked in CheckOneCameraPress), as MoveAfArea has since #426 (CheckAfAreaPress). What
    // stays here is the check with the flag off: a CaptureOne press with its own fields is still an unknown press unless its own part
    // is offered, and no other part opens it.
    const auto one_fields = RecalPressRequest("CaptureOne", id, ",\"cameraAlias\":\"CAM-A\",\"seenSerial\":3");
    const auto not_offered = ParseWpdAgentV3Request(one_fields, aliases);
    Check(!not_offered.ok && not_offered.rejection == Rejection::UnknownPress, "a CaptureOne press with its fields is unknown when not offered");
    const auto flags_only = ParseWpdAgentV3Request(one_fields, aliases, true, true, true);
    Check(!flags_only.ok && flags_only.rejection == Rejection::UnknownPress, "the other flags do not open CaptureOne");
    for (const auto& other : {only_af, only_calibration}) {
        const auto wrong = ParseWpdAgentV3Request(one_fields, aliases, false, false, false, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "another part does not open CaptureOne");
    }
    Check(ParseWpdAgentV3Request(one_fields, aliases, false, false, false, only_one_camera).ok, "its own part opens CaptureOne");
}

// The control ledger holds the Recalibration press with the other control presses, whatever its action.
void CheckRecalibrationLedger(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::Recalibration, PressId(1)) == Outcome::Fresh && ledger.ControlSize() == 1U &&
        ledger.StepSize() == 0U && ledger.FocusSize() == 0U && ledger.SettingsSize() == 0U,
        "a Recalibration press id goes to the control table");
    Check(ledger.Remember(Press::StartLive, PressId(1)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::Recalibration, PressId(1)) == Outcome::AlreadySeen, "an id is single-use across the presses");
    Check(ledger.Remember(Press::StepPosition, PressId(2)) == Outcome::Fresh &&
        ledger.Remember(Press::Recalibration, PressId(2)) == Outcome::AlreadySeen, "an id of another table is not reused");
    // The ids that follow the filled range (the control table holds 65,536 ids, so a fixed small id would already be in it).
    const std::uint32_t after_filled_ids = 1000U + static_cast<std::uint32_t>(kWpdAgentV3ControlLedgerCapacity) + 1U;
    for (std::uint32_t i = 0; ledger.ControlSize() < kWpdAgentV3ControlLedgerCapacity; ++i) {
        if (ledger.Remember(Press::Recalibration, PressId(1000U + i)) != Outcome::Fresh) break;
    }
    Check(ledger.ControlSize() == kWpdAgentV3ControlLedgerCapacity &&
        ledger.Remember(Press::Recalibration, PressId(after_filled_ids)) == Outcome::TableFull,
        "a full control table refuses a Recalibration press");
    Check(ledger.Remember(Press::StopLive, PressId(after_filled_ids + 1U)) == Outcome::FreshNotRemembered,
        "a full control table still lets a StopLive through");

    // The judgement: a refusal of the press is one of its seven codes, and another code is a failure that is never sent.
    WpdAgentV3PressLedger fresh;
    WpdAgentV3Request request;
    request.operation = Operation::Press;
    request.press = Press::Recalibration;
    request.press_id = PressId(7);
    request.recalibration_action = RecalAction::ShootMat;
    request.seen_flow_serial = 5;
    const auto held = WpdAgentV3JudgePress(request, fresh, aliases, [] { return std::optional<Code>(Code::CameraHold); });
    Check(held.rejection == Rejection::PressNotAllowed && held.code == Code::CameraHold, "a code of the press is sent");
    request.press_id = PressId(8);
    const auto wrong = WpdAgentV3JudgePress(request, fresh, aliases, [] { return std::optional<Code>(Code::LiveRunning); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code that is not of the press is not sent");
    request.press_id = PressId(9);
    const auto taken = WpdAgentV3JudgePress(request, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted Recalibration press is remembered");
}

void CheckRecalibrationPress(const std::vector<std::string>& aliases) {
    const std::string id = PressId(51);
    const auto cases = RecalCases();
    const WpdAgentV3OptionalParts offered{.calibration = true};

    // The nine words, in order and spelling, read back; a spelling is exact.
    for (const auto& item : cases) {
        Check(WpdAgentV3RecalibrationActionName(item.action) == item.name && WpdAgentV3RecalibrationActionFromName(item.name) == item.action,
            "an action name reads back", item.name);
    }
    Check(!WpdAgentV3RecalibrationActionFromName("Open") && !WpdAgentV3RecalibrationActionFromName("shoot_mat") &&
        !WpdAgentV3RecalibrationActionFromName("") &&
        WpdAgentV3RecalibrationActionName(static_cast<RecalAction>(99)).empty(), "an action name is exact");

    // Each action: the fields it carries are read and written back to the same bytes, and the answer repeats them.
    for (const auto& item : cases) {
        const auto request = RecalPressRequest("Recalibration", id, RecalFields(item));
        const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, offered);
        Check(parsed.ok, "a Recalibration press is read", item.name);
        if (!parsed.ok) continue;
        Check(parsed.request.operation == Operation::Press && parsed.request.press == Press::Recalibration &&
            parsed.request.press_id == id && parsed.request.recalibration_action == item.action &&
            parsed.request.seen_flow_serial == (item.flow ? 481259U : 0U) &&
            parsed.request.seen_outcome_id == (item.outcome ? 733140U : 0U),
            "the fields of the press are read", item.name);
        Check(BuildWpdAgentV3Request(parsed.request) == request, "the press round trips to the same bytes", item.name);

        const auto payload = WpdAgentV3PressPayloadOf(parsed.request);
        const auto answer = BuildWpdAgentV3PressResponse(parsed.request.request_id, payload);
        const auto read = ParseWpdAgentV3Response(answer, Expectation::ForPress(parsed.request.request_id, payload));
        Check(read.ok, "the answer to the press is read", read.violation);
        const auto* repeated = read.ok ? std::get_if<WpdAgentV3PressPayload>(&read.response.payload) : nullptr;
        Check(repeated != nullptr && repeated->press == Press::Recalibration && repeated->recalibration_action == item.action &&
            repeated->seen_flow_serial == payload.seen_flow_serial && repeated->seen_outcome_id == payload.seen_outcome_id,
            "the answer repeats the press", item.name);

        // Another action, or another number, is not the press that was sent.
        auto other = payload;
        other.recalibration_action = item.action == RecalAction::Leave ? RecalAction::Abort : RecalAction::Leave;
        Check(!ParseWpdAgentV3Response(answer, Expectation::ForPress(parsed.request.request_id, other)).ok,
            "an answer for another action is refused", item.name);
        if (item.flow) {
            other = payload;
            other.seen_flow_serial += 1U;
            Check(!ParseWpdAgentV3Response(answer, Expectation::ForPress(parsed.request.request_id, other)).ok,
                "an answer for another flow serial is refused", item.name);
        }
        if (item.outcome) {
            other = payload;
            other.seen_outcome_id += 1U;
            Check(!ParseWpdAgentV3Response(answer, Expectation::ForPress(parsed.request.request_id, other)).ok,
                "an answer for another outcome id is refused", item.name);
        }
    }

    // The ends of the numbers: 1 and 2,147,483,647 are read.
    for (const std::uint32_t number : {1U, 2147483647U}) {
        const auto request = RecalPressRequest("Recalibration", id, RecalFields(cases[4], number, number));
        const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, offered);
        Check(parsed.ok && parsed.request.seen_flow_serial == number && parsed.request.seen_outcome_id == number,
            "an end of the range is read", std::to_string(number));
    }

    // The order of the refusals (the order of the camera settings press): the action, the fields of the action, the types and
    // ranges of the numbers, then the press id.
    const auto refusal = [&](const std::string& request) { return RecalRefusal(request, aliases); };
    Check(refusal(RecalPressRequest("Recalibration", id)) == Rejection::UnexpectedField, "a press without an action");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":3")) == Rejection::InvalidFieldType,
        "an action that is not a string");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":null")) == Rejection::InvalidFieldType,
        "an action that is null");
    for (const std::string_view word : {"Open", "ShootMat", "calibrate", "shoot_mat", "use ", ""}) {
        Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"" + std::string(word) + "\",\"seenFlowSerial\":1")) ==
                  Rejection::UnknownPress,
            "an action that is not one of the nine is an unknown press", word);
    }
    // A missing and an extra field.
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"open\",\"seenFlowSerial\":1")) == Rejection::UnexpectedField,
        "open carries no flow serial");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"shootMat\"")) == Rejection::UnexpectedField,
        "shootMat carries a flow serial");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"shootMat\",\"seenFlowSerial\":1,\"seenOutcomeId\":1")) ==
              Rejection::UnexpectedField, "shootMat carries no outcome id");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"leave\",\"seenFlowSerial\":1,\"seenOutcomeId\":1")) ==
              Rejection::UnexpectedField, "leave carries no outcome id");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"use\",\"seenFlowSerial\":1")) == Rejection::UnexpectedField,
        "use carries an outcome id");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"use\",\"seenOutcomeId\":1")) == Rejection::UnexpectedField,
        "use carries a flow serial");
    Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"abort\",\"seenFlowSerial\":1,\"x\":1")) ==
              Rejection::UnexpectedField, "a field that is not documented");
    Check(refusal(RecalPressRequest("Recalibration", id,
              ",\"action\":\"retake\",\"seenFlowSerial\":1,\"seenOutcomeId\":1,\"value\":5")) == Rejection::UnexpectedField,
        "a value has no field");
    // The numbers: 0, past the end, negative and not a number are the wrong type.
    for (const std::string_view text : {"0", "2147483648", "-1", "\"5\"", "null", "true"}) {
        Check(refusal(RecalPressRequest("Recalibration", id, ",\"action\":\"shootMat\",\"seenFlowSerial\":" + std::string(text))) ==
                  Rejection::InvalidFieldType, "a flow serial of the wrong kind or range", text);
        Check(refusal(RecalPressRequest("Recalibration", id,
                  ",\"action\":\"quit\",\"seenFlowSerial\":1,\"seenOutcomeId\":" + std::string(text))) ==
                  Rejection::InvalidFieldType, "an outcome id of the wrong kind or range", text);
    }
    // The press id is last: a bad id is refused only when the rest is right, and the rest is refused before it.
    for (const std::string_view bad : {"short", "0000000000000000000000000000000", "00000000000000000000000000000000",
             "ABCDEF0123456789ABCDEF0123456789", "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"}) {
        Check(refusal(RecalPressRequest("Recalibration", bad, RecalFields(cases[0]))) == Rejection::InvalidPressId,
            "a press id of the wrong form", bad);
    }
    Check(refusal(RecalPressRequest("Recalibration", "short", ",\"action\":\"nonsense\"")) == Rejection::UnknownPress,
        "the action is refused before the press id");
    Check(refusal(RecalPressRequest("Recalibration", "short", ",\"action\":\"shootMat\"")) == Rejection::UnexpectedField,
        "the fields are refused before the press id");
    Check(refusal(RecalPressRequest("Recalibration", "short", ",\"action\":\"shootMat\",\"seenFlowSerial\":0")) ==
              Rejection::InvalidFieldType, "the numbers are refused before the press id");
    Check(refusal(RecalOperationRequest("press", "{\"press\":\"Recalibration\",\"pressId\":7,\"action\":\"open\"}")) ==
              Rejection::InvalidFieldType, "a press id that is not a string");

    // The refusals the reader on the client side reads for this press: those of the form of the request, the press id and a code of
    // the press, and UnknownPress and UnsupportedOperation for an Agent built without it; none of a camera.
    const auto sent = WpdAgentV3PressPayloadOf(
        ParseWpdAgentV3Request(RecalPressRequest("Recalibration", id, RecalFields(cases[1])), aliases, false, false, false, offered)
            .request);
    const auto expectation = Expectation::ForPress("wd-8001", sent);
    for (const auto code : WpdAgentV3PressCodesOf(Press::Recalibration)) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3PressNotAllowed("wd-8001", Press::Recalibration, code), expectation).ok,
            "a refusal with a code of the press is read", WpdAgentV3PressCodeName(code));
    }
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure, Rejection::UnknownPress, Rejection::InvalidPressId,
             Rejection::PressAlreadySeen, Rejection::PressIdTableFull}) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok,
            "a refusal of the press is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownCameraAlias, Rejection::UnknownDirection, Rejection::CameraNotMovable,
             Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok,
            "a refusal of another operation is refused", WpdAgentV3RejectionCode(code));
    }
    // A code of another press is not read, and the writer does not write a code that is not of the press.
    Check(!ParseWpdAgentV3Response(
              BuildWpdAgentV3PressNotAllowed("wd-8001", Press::AutoAdjust, Code::AutoAdjustUnavailable), expectation).ok,
        "a code of another press is refused");
    Check(CalThrows([] { static_cast<void>(BuildWpdAgentV3PressNotAllowed("wd-8001", Press::Recalibration, Code::LiveRunning)); }),
        "the writer does not write a code that is not of the press");

    // The writer does not write a number or an action that the reader would refuse.
    WpdAgentV3Request bad;
    bad.request_id = "wd-8001";
    bad.operation = Operation::Press;
    bad.press = Press::Recalibration;
    bad.press_id = id;
    bad.recalibration_action = RecalAction::ShootMat;
    bad.seen_flow_serial = 0;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(bad)); }), "a flow serial of 0 is not written");
    bad.recalibration_action = RecalAction::Use;
    bad.seen_flow_serial = 1;
    bad.seen_outcome_id = 0;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(bad)); }), "an outcome id of 0 is not written");
    bad.recalibration_action = static_cast<RecalAction>(99);
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(bad)); }), "an action that is not one of the nine is not written");
}

// ---------------------------------------------------------------------------
// The answer to `calibration`
// ---------------------------------------------------------------------------

WpdAgentV3Row CalRow(std::string_view kind, std::string_view text) { return WpdAgentV3Row{std::string(kind), std::string(text)}; }

WpdAgentV3CalibrationChoice CalChoice(
    RecalAction action, std::string label, bool enabled = true, std::string reason = {}, bool safe = false) {
    return WpdAgentV3CalibrationChoice{action, std::move(label), enabled, std::move(reason), safe};
}

WpdAgentV3CalibrationOutcome CalOutcome(WpdAgentV3Verdict verdict) {
    WpdAgentV3CalibrationOutcome outcome;
    outcome.outcome_id = 733140U;
    outcome.verdict = verdict;
    outcome.unverified_kind = verdict == WpdAgentV3Verdict::UsableUnverified ? WpdAgentV3UnverifiedKind::LineNotMet
                                                                              : WpdAgentV3UnverifiedKind::None;
    outcome.run_id = "run-222-2";
    if (verdict != WpdAgentV3Verdict::Unusable) {
        outcome.images = {WpdAgentV3CalibrationImage{WpdAgentV3ImagePart::Sample, std::string(64, 'a'), 644U},
                          WpdAgentV3CalibrationImage{WpdAgentV3ImagePart::SeamCrops, std::string(64, 'b'), 1024U}};
        outcome.seam_columns = WpdAgentV3SeamColumns{16U, std::optional<std::uint32_t>(17U)};
    }
    return outcome;
}

// A valid answer for each step, as the document lists them.
WpdAgentV3Calibration CalAnswer(CalPhase phase, WpdAgentV3Verdict verdict = WpdAgentV3Verdict::Usable) {
    WpdAgentV3Calibration calibration;
    calibration.phase = phase;
    calibration.flow_serial = 481259U;
    calibration.entry_rows = {CalRow("text", "Place the mat, then press the button.")};
    switch (phase) {
    case CalPhase::Idle:
        calibration.choices = {CalChoice(RecalAction::Open, "Start the calibration")};
        break;
    case CalPhase::Guide:
        calibration.rows = {CalRow("head", "Put the mat on the table.")};
        calibration.choices = {CalChoice(RecalAction::ShootMat, "Shoot the mat"), CalChoice(RecalAction::Leave, "Leave")};
        break;
    case CalPhase::CapturingMat:
    case CalPhase::CapturingDrawing:
    case CalPhase::Composing:
        calibration.rows = {CalRow("progress", "Working.")};
        calibration.busy = true;
        break;
    case CalPhase::AwaitingDrawing:
        calibration.rows = {CalRow("text", "Put the drawing on the mat.")};
        calibration.choices = {CalChoice(RecalAction::ShootDrawing, "Shoot the drawing"), CalChoice(RecalAction::Leave, "Leave")};
        break;
    case CalPhase::Computing:
        calibration.rows = {CalRow("progress", "Computing.")};
        calibration.busy = true;
        calibration.choices = {CalChoice(RecalAction::Abort, "Stop")};
        break;
    case CalPhase::Result:
        calibration.rows = {CalRow("head", "The result."), CalRow("number", "Seam moved by 1 pixel.")};
        calibration.outcome = CalOutcome(verdict);
        if (verdict == WpdAgentV3Verdict::Usable) {
            calibration.choices = {CalChoice(RecalAction::Use, "Use"), CalChoice(RecalAction::Retake, "Retake"),
                                   CalChoice(RecalAction::Quit, "Quit", true, {}, true)};
        } else if (verdict == WpdAgentV3Verdict::UsableUnverified) {
            calibration.choices = {CalChoice(RecalAction::UseUnchecked, "Use unchecked"), CalChoice(RecalAction::Retake, "Retake"),
                                   CalChoice(RecalAction::Quit, "Quit", true, {}, true)};
        } else {
            calibration.choices = {CalChoice(RecalAction::Retake, "Retake"), CalChoice(RecalAction::Quit, "Quit", true, {}, true)};
        }
        break;
    case CalPhase::Committing:
        calibration.rows = {CalRow("progress", "Writing.")};
        calibration.busy = true;
        calibration.outcome = CalOutcome(WpdAgentV3Verdict::Usable);
        break;
    }
    return calibration;
}

bool CalWriterRefuses(const WpdAgentV3Calibration& calibration) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3CalibrationResponse("wd-8101", calibration)); });
}

void CheckCalibrationAnswer() {
    const std::string id = "wd-8101";
    const auto expectation = Expectation::ForCalibration(id);

    // The names of the steps and of the other values, as the document spells them.
    const std::array<std::string_view, 9> phase_names{"idle", "guide", "capturingMat", "awaitingDrawing", "capturingDrawing",
        "computing", "result", "committing", "composing"};
    for (std::size_t index = 0; index < phase_names.size(); ++index) {
        const auto phase = static_cast<CalPhase>(index);
        Check(WpdAgentV3CalibrationPhaseName(phase) == phase_names[index] &&
            WpdAgentV3CalibrationPhaseFromName(phase_names[index]) == phase, "a step name reads back", phase_names[index]);
    }
    Check(!WpdAgentV3CalibrationPhaseFromName("Idle") && !WpdAgentV3CalibrationPhaseFromName("capturing"), "a step name is exact");
    Check(WpdAgentV3VerdictFromName("usableUnverified") == WpdAgentV3Verdict::UsableUnverified && !WpdAgentV3VerdictFromName("Usable") &&
        WpdAgentV3UnverifiedKindFromName("lineNotMet") == WpdAgentV3UnverifiedKind::LineNotMet &&
        !WpdAgentV3UnverifiedKindFromName("line-not-met") &&
        WpdAgentV3ImagePartFromName("seamCrops") == WpdAgentV3ImagePart::SeamCrops && !WpdAgentV3ImagePartFromName("seam-crops") &&
        WpdAgentV3MarkFromName("notCalibrated") == WpdAgentV3Mark::NotCalibrated && !WpdAgentV3MarkFromName("Checked"),
        "the other names are exact");

    // A valid answer of each step is written, read, and written again to the same bytes.
    std::vector<std::pair<std::string, WpdAgentV3Calibration>> valid;
    for (std::size_t index = 0; index < phase_names.size(); ++index) {
        valid.emplace_back(std::string(phase_names[index]), CalAnswer(static_cast<CalPhase>(index)));
    }
    valid.emplace_back("result-usable-unverified", CalAnswer(CalPhase::Result, WpdAgentV3Verdict::UsableUnverified));
    valid.emplace_back("result-unusable", CalAnswer(CalPhase::Result, WpdAgentV3Verdict::Unusable));
    {
        auto with_suggest = CalAnswer(CalPhase::Idle);
        with_suggest.suggest = std::vector<WpdAgentV3Row>{CalRow("text", "Calibrate before the next shoot.")};
        valid.emplace_back("idle-suggest", std::move(with_suggest));
        auto unchecked = CalAnswer(CalPhase::Idle);
        unchecked.in_force.sequence = 4U;
        unchecked.in_force.mark = WpdAgentV3Mark::Unchecked;
        unchecked.in_force.chip = "Unchecked calibration";
        unchecked.in_force.rows = {CalRow("mark", "The calibration in use was not checked.")};
        valid.emplace_back("idle-unchecked", std::move(unchecked));
        auto checked = CalAnswer(CalPhase::Idle);
        checked.in_force.sequence = 999'999U;
        checked.in_force.mark = WpdAgentV3Mark::Checked;
        valid.emplace_back("idle-checked", std::move(checked));
        auto no_previous = CalAnswer(CalPhase::Result);
        no_previous.outcome->seam_columns->previous_px.reset();
        valid.emplace_back("result-no-previous-seam", std::move(no_previous));
        auto full = CalAnswer(CalPhase::Idle);
        full.entry_rows.assign(kWpdAgentV3MaxCalibrationRows, CalRow("text", "A row."));
        full.rows.assign(kWpdAgentV3MaxCalibrationRows, CalRow("notice", "A row."));
        valid.emplace_back("idle-sixteen-rows", std::move(full));
        auto disabled = CalAnswer(CalPhase::Idle);
        disabled.choices = {CalChoice(RecalAction::Open, "Start the calibration", false, "A hold is up.")};
        valid.emplace_back("idle-open-disabled", std::move(disabled));
    }
    for (const auto& item : valid) {
        const std::string& name = item.first;
        const WpdAgentV3Calibration& calibration = item.second;
        Check(CheckWpdAgentV3Calibration(calibration) == nullptr, "a valid answer passes its own check", name);
        std::string text;
        try {
            text = BuildWpdAgentV3CalibrationResponse(id, calibration);
        } catch (...) {
            Check(false, "a valid answer is written", name);
            continue;
        }
        const auto read = ParseWpdAgentV3Response(text, expectation);
        Check(read.ok && read.response.success && read.response.result_code == "Calibration", "a valid answer is read",
            name + ": " + read.violation);
        const auto* got = read.ok ? std::get_if<WpdAgentV3Calibration>(&read.response.payload) : nullptr;
        Check(got != nullptr && BuildWpdAgentV3CalibrationResponse(id, *got) == text, "an answer round trips to the same bytes", name);
        Check(got != nullptr && got->phase == calibration.phase && got->flow_serial == calibration.flow_serial &&
            got->busy == calibration.busy && got->choices.size() == calibration.choices.size() &&
            got->outcome.has_value() == calibration.outcome.has_value() && got->suggest.has_value() == calibration.suggest.has_value(),
            "the read answer is the answer written", name);
        // The answer is not the answer of another operation.
        Check(!ParseWpdAgentV3Response(text, Expectation::ForSeamView(id)).ok, "the answer is not the answer of another operation", name);
    }

    // Each rule that the answer decides alone: the check refuses it and the writer does not write it.
    using Edit = std::function<void(WpdAgentV3Calibration&)>;
    const auto broken = [&](std::string_view name, CalPhase phase, const Edit& edit) {
        auto calibration = CalAnswer(phase);
        edit(calibration);
        Check(CheckWpdAgentV3Calibration(calibration) != nullptr, "a broken answer is refused by the check", name);
        Check(CalWriterRefuses(calibration), "a broken answer is not written", name);
    };
    broken("flow serial 0", CalPhase::Idle, [](auto& c) { c.flow_serial = 0U; });
    broken("flow serial past the end", CalPhase::Idle, [](auto& c) { c.flow_serial = 2147483648U; });
    broken("no entry rows", CalPhase::Idle, [](auto& c) { c.entry_rows.clear(); });
    broken("too many entry rows", CalPhase::Idle,
        [](auto& c) { c.entry_rows.assign(kWpdAgentV3MaxCalibrationRows + 1U, CalRow("text", "A row.")); });
    broken("too many rows", CalPhase::Idle,
        [](auto& c) { c.rows.assign(kWpdAgentV3MaxCalibrationRows + 1U, CalRow("text", "A row.")); });
    broken("no rows outside idle", CalPhase::Guide, [](auto& c) { c.rows.clear(); });
    broken("row kind of the wrong shape", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("a kind", "A row.")}; });
    broken("empty row text", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "")}; });
    broken("busy in a step that waits", CalPhase::Guide, [](auto& c) { c.busy = true; });
    broken("not busy in a step that works", CalPhase::Computing, [](auto& c) { c.busy = false; });
    broken("choices of another step", CalPhase::Guide, [](auto& c) { c.choices = {CalChoice(RecalAction::Open, "Open")}; });
    broken("choices in another order", CalPhase::Guide, [](auto& c) { std::swap(c.choices[0], c.choices[1]); });
    broken("a choice missing", CalPhase::Guide, [](auto& c) { c.choices.pop_back(); });
    broken("choices in a step that works", CalPhase::CapturingMat,
        [](auto& c) { c.choices = {CalChoice(RecalAction::Abort, "Stop")}; });
    broken("more choices than the limit", CalPhase::Result,
        [](auto& c) { c.choices.assign(kWpdAgentV3MaxCalibrationChoices + 1U, CalChoice(RecalAction::Quit, "Quit")); });
    broken("use for a verdict that is unverified", CalPhase::Result,
        [](auto& c) { c.outcome = CalOutcome(WpdAgentV3Verdict::UsableUnverified); });
    broken("useUnchecked for a verdict that is usable", CalPhase::Result,
        [](auto& c) { c.choices[0] = CalChoice(RecalAction::UseUnchecked, "Use unchecked"); });
    broken("empty label", CalPhase::Idle, [](auto& c) { c.choices[0].label.clear(); });
    broken("reason on an enabled choice", CalPhase::Idle, [](auto& c) { c.choices[0].reason = "A reason."; });
    broken("disabled choice without a reason", CalPhase::Idle, [](auto& c) { c.choices[0].enabled = false; });
    broken("a choice that cannot be disabled is disabled", CalPhase::Result, [](auto& c) {
        c.choices[0].enabled = false;
        c.choices[0].reason = "A reason.";
    });
    broken("leave disabled", CalPhase::Guide, [](auto& c) {
        c.choices[1].enabled = false;
        c.choices[1].reason = "A reason.";
    });
    broken("the safe mark on a choice that is not quit", CalPhase::Idle, [](auto& c) { c.choices[0].safe = true; });
    broken("outcome in a step without one", CalPhase::Idle, [](auto& c) { c.outcome = CalOutcome(WpdAgentV3Verdict::Usable); });
    broken("no outcome in the result", CalPhase::Result, [](auto& c) {
        c.outcome.reset();
        c.choices.clear();
    });
    broken("outcome id 0", CalPhase::Result, [](auto& c) { c.outcome->outcome_id = 0U; });
    broken("outcome id past the end", CalPhase::Result, [](auto& c) { c.outcome->outcome_id = 2147483648U; });
    broken("run id of the wrong form", CalPhase::Result, [](auto& c) { c.outcome->run_id = "run-1"; });
    broken("unverified kind on a usable verdict", CalPhase::Result,
        [](auto& c) { c.outcome->unverified_kind = WpdAgentV3UnverifiedKind::Unchecked; });
    broken("unverified verdict without a kind", CalPhase::Result, [](auto& c) {
        c.outcome = CalOutcome(WpdAgentV3Verdict::UsableUnverified);
        c.outcome->unverified_kind = WpdAgentV3UnverifiedKind::None;
        c.choices[0] = CalChoice(RecalAction::UseUnchecked, "Use unchecked");
    });
    broken("an image part twice", CalPhase::Result, [](auto& c) { c.outcome->images[1].part = WpdAgentV3ImagePart::Sample; });
    broken("more images than the limit", CalPhase::Result, [](auto& c) {
        c.outcome->images.push_back(WpdAgentV3CalibrationImage{WpdAgentV3ImagePart::Sample, std::string(64, 'c'), 1U});
    });
    broken("digest of the wrong form", CalPhase::Result, [](auto& c) { c.outcome->images[0].sha256 = "abc"; });
    broken("image size 0", CalPhase::Result, [](auto& c) { c.outcome->images[0].bytes = 0U; });
    broken("seam columns without a sample image", CalPhase::Result,
        [](auto& c) { c.outcome->images.erase(c.outcome->images.begin()); });
    broken("a sample image without seam columns", CalPhase::Result, [](auto& c) { c.outcome->seam_columns.reset(); });
    broken("a usable verdict without a sample", CalPhase::Result, [](auto& c) {
        c.outcome->images.clear();
        c.outcome->seam_columns.reset();
    });
    broken("sequence 0", CalPhase::Idle, [](auto& c) { c.in_force.sequence = 0U; });
    broken("sequence past the end", CalPhase::Idle, [](auto& c) { c.in_force.sequence = 1'000'000U; });
    broken("chip with a mark that has none", CalPhase::Idle, [](auto& c) {
        c.in_force.sequence = 3U;
        c.in_force.mark = WpdAgentV3Mark::Checked;
        c.in_force.chip = "A chip.";
    });
    broken("a mark that needs a chip, without one", CalPhase::Idle, [](auto& c) {
        c.in_force.sequence = 3U;
        c.in_force.mark = WpdAgentV3Mark::LineNotMet;
        c.in_force.rows = {CalRow("mark", "A row.")};
    });
    broken("rows of the condition in force without a chip", CalPhase::Idle, [](auto& c) {
        c.in_force.sequence = 3U;
        c.in_force.mark = WpdAgentV3Mark::Checked;
        c.in_force.rows = {CalRow("mark", "A row.")};
    });
    broken("a chip without its row", CalPhase::Idle, [](auto& c) {
        c.in_force.sequence = 3U;
        c.in_force.mark = WpdAgentV3Mark::Unknown;
        c.in_force.chip = "A chip.";
    });
    broken("no sequence and a mark that is not notCalibrated", CalPhase::Idle,
        [](auto& c) { c.in_force.mark = WpdAgentV3Mark::Checked; });
    broken("a suggestion outside the idle step", CalPhase::Guide,
        [](auto& c) { c.suggest = std::vector<WpdAgentV3Row>{CalRow("text", "A row.")}; });
    broken("a suggestion without a row", CalPhase::Idle, [](auto& c) { c.suggest = std::vector<WpdAgentV3Row>{}; });
    broken("a camera alias in a row", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "Move CAM-B to the left.")}; });
    broken("a camera alias in a choice", CalPhase::Idle, [](auto& c) { c.choices[0].label = "Start with CAM-A"; });
    broken("a time in a row", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "Finished at 12:30.")}; });
    broken("a date in a row", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "Done on 2026-12-08.")}; });
    broken("a run id in a row", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "See run-123-4.")}; });
    broken("a path in a row", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", "Saved to C:\\data\\calibration.")}; });
    broken("a sentence past 512 bytes", CalPhase::Idle, [](auto& c) { c.rows = {CalRow("text", std::string(513, 'x'))}; });
    {
        auto at_limit = CalAnswer(CalPhase::Idle);
        at_limit.rows = {CalRow("text", std::string(kWpdAgentMaxTextBytes, 'x'))};
        Check(CheckWpdAgentV3Calibration(at_limit) == nullptr, "a sentence of 512 bytes is allowed");
    }
    {
        auto unknown_action = CalAnswer(CalPhase::Idle);
        unknown_action.choices[0].action = static_cast<RecalAction>(99);
        Check(CalWriterRefuses(unknown_action), "an action that is not one of the nine is not written");
    }
    Check(CalThrows([] { static_cast<void>(BuildWpdAgentV3CalibrationResponse("not an id", CalAnswer(CalPhase::Idle))); }),
        "the writer does not write an answer for a request id that is not one");

    // The reader holds the documented fields only, each of its type and range. A change that breaks a rule of the answer is the
    // check's, which the reader applies after reading.
    const std::string text = BuildWpdAgentV3CalibrationResponse(id, CalAnswer(CalPhase::Result));
    const auto mutate = [&](std::string_view name, const std::function<void(JsonValue&)>& edit) {
        auto json = Parse(text);
        edit(json);
        const auto read = ParseWpdAgentV3Response(Write(json), expectation);
        Check(!read.ok && read.verdict == WpdAgentV3ReaderVerdict::Violation, "a change of the answer is refused by the reader", name);
    };
    mutate("a field that is not documented",
        [](JsonValue& json) { At(json, {"payload"}).object.emplace("extra", Value(JsonKind::string, "x")); });
    mutate("the cameras in the answer", [](JsonValue& json) { At(json, {"payload"}).object.emplace("cameras", Parse("[]")); });
    for (const std::string_view field : {"phase", "flowSerial", "entryRows", "rows", "busy", "choices", "outcome", "inForce", "suggest"}) {
        mutate("a field missing: " + std::string(field), [field](JsonValue& json) { At(json, {"payload"}).object.erase(std::string(field)); });
    }
    mutate("a step that is not one", [](JsonValue& json) { At(json, {"payload", "phase"}) = Value(JsonKind::string, "Result"); });
    mutate("a step that is not a string", [](JsonValue& json) { At(json, {"payload", "phase"}) = Value(JsonKind::number, "6"); });
    for (const std::string_view bad : {"0", "2147483648", "-1"}) {
        mutate("a flow serial of " + std::string(bad), [bad](JsonValue& json) {
            At(json, {"payload", "flowSerial"}) = Value(JsonKind::number, std::string(bad));
        });
    }
    mutate("a flow serial that is a string",
        [](JsonValue& json) { At(json, {"payload", "flowSerial"}) = Value(JsonKind::string, "7"); });
    mutate("busy that is not a boolean", [](JsonValue& json) { At(json, {"payload", "busy"}) = Value(JsonKind::string, "false"); });
    mutate("a row with a field that is not documented", [](JsonValue& json) {
        At(json, {"payload", "rows", "0"}).object.emplace("extra", Value(JsonKind::string, "x"));
    });
    mutate("a choice action of another spelling",
        [](JsonValue& json) { At(json, {"payload", "choices", "0", "action"}) = Value(JsonKind::string, "Use"); });
    mutate("a choice field missing", [](JsonValue& json) { At(json, {"payload", "choices", "0"}).object.erase("safe"); });
    mutate("a choice flag that is not a boolean",
        [](JsonValue& json) { At(json, {"payload", "choices", "0", "enabled"}) = Value(JsonKind::string, "true"); });
    mutate("a verdict of another spelling",
        [](JsonValue& json) { At(json, {"payload", "outcome", "verdict"}) = Value(JsonKind::string, "Usable"); });
    mutate("an unverified kind of the record's spelling", [](JsonValue& json) {
        At(json, {"payload", "outcome", "unverifiedKind"}) = Value(JsonKind::string, "line-not-met");
    });
    mutate("an outcome id of 0",
        [](JsonValue& json) { At(json, {"payload", "outcome", "outcomeId"}) = Value(JsonKind::number, "0"); });
    mutate("an image part of another spelling", [](JsonValue& json) {
        At(json, {"payload", "outcome", "images", "1", "part"}) = Value(JsonKind::string, "seam-crops");
    });
    mutate("an image size of 0",
        [](JsonValue& json) { At(json, {"payload", "outcome", "images", "0", "bytes"}) = Value(JsonKind::number, "0"); });
    mutate("a digest that is not hex", [](JsonValue& json) {
        At(json, {"payload", "outcome", "images", "0", "sha256"}) = Value(JsonKind::string, std::string(64, 'g'));
    });
    mutate("a seam column that is negative",
        [](JsonValue& json) { At(json, {"payload", "outcome", "seamColumns", "newPx"}) = Value(JsonKind::number, "-1"); });
    mutate("seam columns that are neither an object nor null",
        [](JsonValue& json) { At(json, {"payload", "outcome", "seamColumns"}) = Value(JsonKind::string, "x"); });
    mutate("an outcome that is neither an object nor null",
        [](JsonValue& json) { At(json, {"payload", "outcome"}) = Value(JsonKind::boolean, {}, true); });
    mutate("a mark of another spelling",
        [](JsonValue& json) { At(json, {"payload", "inForce", "mark"}) = Value(JsonKind::string, "Checked"); });
    mutate("a sequence of 0", [](JsonValue& json) { At(json, {"payload", "inForce", "sequence"}) = Value(JsonKind::number, "0"); });
    mutate("a sequence past the end",
        [](JsonValue& json) { At(json, {"payload", "inForce", "sequence"}) = Value(JsonKind::number, "1000000"); });
    mutate("a condition in force field missing", [](JsonValue& json) { At(json, {"payload", "inForce"}).object.erase("chip"); });
    mutate("a suggestion in the result step", [](JsonValue& json) {
        At(json, {"payload", "suggest"}) = Parse("{\"rows\":[{\"kind\":\"text\",\"text\":\"Try again.\"}]}");
    });
    mutate("a suggestion with a field that is not documented",
        [](JsonValue& json) { At(json, {"payload", "suggest"}) = Parse("{\"rows\":[],\"x\":1}"); });
    mutate("a camera alias in a row", [](JsonValue& json) {
        At(json, {"payload", "rows", "0", "text"}) = Value(JsonKind::string, "Move CAM-B to the left.");
    });
    mutate("a choice that does not fit the step",
        [](JsonValue& json) { At(json, {"payload", "choices", "0", "action"}) = Value(JsonKind::string, "open"); });

    // The refusals that the reader reads for this operation: those of the form of the request, UnsupportedOperation and
    // AgentFailure. The operation has no press and no camera, so another refusal is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto read = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(read.ok && !read.response.success && read.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen,
             Rejection::PressIdTableFull, Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable,
             Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok,
            "a refusal of another operation is refused", WpdAgentV3RejectionCode(code));
    }
}

// The judgement of a Recalibration press the way the Agent makes it: the id goes to the ledger, then the session says whether the press
// is refused now (`refusal`), and the answer is the one the Agent writes.
std::string JudgeRecalibration(
    const WpdAgentV3Request& request, WpdAgentV3PressLedger& ledger, const std::vector<std::string>& aliases,
    std::optional<Code> refusal, bool& refused) {
    const auto judgment = WpdAgentV3JudgePress(request, ledger, aliases, [&] { return refusal; });
    refused = judgment.rejection.has_value();
    return BuildWpdAgentV3PressAnswer(request, judgment);
}

// The samples of the section `calibration` of the index (#351, #439): the tables against the codec's, then every sample read and written
// back the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckCalibrationSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("calibration").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::Calibration) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::Calibration) &&
        section.at("press").string == WpdAgentV3PressName(Press::Recalibration), "calibration index names");
    const auto names = [&](const char* field, const auto& expected) {
        Check(std::ranges::equal(Strings(section.at(field)), expected), "calibration index names/order", field);
    };
    names("phases", kWpdAgentV3CalibrationPhaseNames);
    names("actions", kWpdAgentV3RecalibrationActionNames);
    names("verdicts", kWpdAgentV3VerdictNames);
    names("unverifiedKinds", kWpdAgentV3UnverifiedKindNames);
    names("imageParts", kWpdAgentV3ImagePartNames);
    names("marks", kWpdAgentV3MarkNames);
    std::vector<std::string_view> own_codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::Recalibration)) own_codes.push_back(WpdAgentV3PressCodeName(code));
    names("pressNotAllowedCodes", own_codes);
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "calibration index limit", key);
    };
    limit("maxRows", kWpdAgentV3MaxCalibrationRows);
    limit("maxChoices", kWpdAgentV3MaxCalibrationChoices);
    limit("maxImages", kWpdAgentV3MaxOutcomeImages);
    limit("maxSequence", kWpdAgentV3MaxSequence);
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);

    // The fixed tables and the counts of the cases are the ones before: the part has no code and no press of the fixed table, and hello
    // does not name it.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U &&
        own_codes.size() == 7U, "the recalibration is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("calibration", 0) != 0U, "the calibration samples are not among the cases",
            item.object.at("id").string);
    }
    for (const auto press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string, "the press table of hello does not hold Recalibration", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("Recalibration") == std::string::npos && hello.find("calibration") == std::string::npos,
        "hello does not name the recalibration");

    // Every calibration file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("calibration")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the calibration files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    const WpdAgentV3PressPayload stand_in{.press = Press::Recalibration, .press_id = PressId(1)};
    std::set<std::string> ids;
    std::set<std::string> phases;
    std::set<std::string> verdicts;
    std::set<std::string> marks;
    std::set<std::string> accepted_actions;
    std::set<std::string> codes;
    std::set<std::string> refused_results;
    std::size_t states = 0, invalid = 0, read_refusals = 0, press_accepts = 0, press_refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "calibration sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const bool is_press = fields.at("operation").string == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            // The two invalid answers that carry a forbidden sentence are the point of the sample.
            if (kind != "invalid") Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, WpdAgentV3OptionalParts{.calibration = offered});
            const std::string result_code = fields.at("resultCode").string;

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it, and the
                // client's reader reads it as a refusal of the operation (of the press, for a press).
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto expectation = is_press ? Expectation::ForPress(parsed.request_id, stand_in)
                                                  : Expectation::ForCalibration(parsed.request_id);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                Check(received.ok && !received.response.success && received.response.result_code == result_code,
                    id, "the refusal is read: " + received.violation);
                (is_press ? press_refusals : read_refusals) += 1;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind != "refuse" || result_code == "PressNotAllowed" || result_code == "PressAlreadySeen", id,
                "a refused request that is read is refused by the session or the ledger");
            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);

            if (!is_press) {
                Check(parsed.request.operation == Operation::Calibration, id, "the read is a calibration");
                if (kind == "invalid") {
                    // An answer that breaks one rule is a violation: nothing of it is handed on.
                    Check(!received.ok && !received.violation.empty(), id, "an invalid answer is refused by the reader");
                    ++invalid;
                    continue;
                }
                Check(kind == "accept" && received.ok, id, received.violation);
                if (!received.ok) continue;
                ++states;
                Check(received.response.success && received.response.result_code == result_code, id, "response code");
                Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                const auto* calibration = std::get_if<WpdAgentV3Calibration>(&received.response.payload);
                Check(calibration != nullptr, id, "the payload is a calibration");
                if (calibration == nullptr) continue;
                Check(CheckWpdAgentV3Calibration(*calibration) == nullptr, id, "the answer passes the check of the header");
                Check(WpdAgentV3CalibrationPhaseName(calibration->phase) == fields.at("phase").string, id, "the phase of the sample");
                phases.insert(std::string(WpdAgentV3CalibrationPhaseName(calibration->phase)));
                marks.insert(std::string(WpdAgentV3MarkName(calibration->in_force.mark)));
                Check(WpdAgentV3MarkName(calibration->in_force.mark) == fields.at("mark").string, id, "the mark of the sample");
                if (calibration->outcome.has_value()) {
                    const auto verdict = std::string(WpdAgentV3VerdictName(calibration->outcome->verdict));
                    verdicts.insert(verdict);
                    Check(verdict == fields.at("verdict").string, id, "the verdict of the sample");
                } else {
                    Check(fields.find("verdict") == fields.end(), id, "a sample without an outcome names no verdict");
                }
                // The answer is not the answer of another operation.
                Check(!ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id,
                    "the answer is not the answer of another operation");
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::Recalibration, id, "the press is a Recalibration");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (const auto after = fields.find("after"); after != fields.end()) {
                for (const auto& predecessor : Strings(after->second)) {
                    const auto before = std::ranges::find_if(section.at("cases").array, [&](const JsonValue& row) {
                        return row.object.at("id").string == predecessor;
                    });
                    if (before == section.at("cases").array.end()) throw std::logic_error("unknown fixture predecessor");
                    const auto prior = ParseWpdAgentV3Request(ReadFile(fixtures / before->object.at("request").string), aliases,
                        false, false, false, WpdAgentV3OptionalParts{.calibration = true});
                    if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                    bool prior_refused = true;
                    Check(JudgeRecalibration(prior.request, ledger, aliases, std::nullopt, prior_refused) ==
                        Compact(ReadFile(fixtures / before->object.at("response").string)) && !prior_refused, id, "predecessor judgment");
                }
            }
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                Check(received.response.success && result_code == "PressAccepted", id, "the press is accepted");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(repeated != nullptr && repeated->press == Press::Recalibration &&
                    WpdAgentV3RecalibrationActionName(repeated->recalibration_action) == fields.at("action").string &&
                    repeated->seen_flow_serial == parsed.request.seen_flow_serial &&
                    repeated->seen_outcome_id == parsed.request.seen_outcome_id, id, "the acceptance repeats the press");
                accepted_actions.insert(fields.at("action").string);
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            const auto code = fields.find("code");
            const std::optional<Code> session_refusal = code == fields.end() ? std::nullopt : WpdAgentV3PressCodeFromName(code->second.string);
            Check(code == fields.end() || session_refusal.has_value(), id, "the code of the sample is a code");
            Check(JudgeRecalibration(parsed.request, ledger, aliases, session_refusal, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code, id, "the refusal is read");
            if (code != fields.end()) {
                Check(result_code == "PressNotAllowed", id, "only PressNotAllowed has a code");
                const auto* payload = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
                Check(payload != nullptr && payload->code == session_refusal, id, "the code is read");
                codes.insert(code->second.string);
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 29U && invalid == 15U && read_refusals == 2U && press_accepts == 9U && press_refusals == 30U,
        "calibration sample counts", std::to_string(states) + "/" + std::to_string(invalid) + "/" + std::to_string(read_refusals) + "/" +
        std::to_string(press_accepts) + "/" + std::to_string(press_refusals));

    // What the samples cover: every step, every verdict, every mark, every action and every code of the press.
    std::set<std::string> every_phase;
    for (const auto name : kWpdAgentV3CalibrationPhaseNames) every_phase.emplace(name);
    Check(phases == every_phase, "every step has an answer");
    Check(verdicts.size() == kWpdAgentV3VerdictNames.size(), "every verdict has an answer");
    Check(marks.size() == kWpdAgentV3MarkNames.size(), "every mark has an answer");
    Check(accepted_actions.size() == kWpdAgentV3RecalibrationActionNames.size(), "every action has an accepted press");
    Check(codes.size() == own_codes.size(), "every code of the press has a refusal");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen",
             "PressNotAllowed", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }

    // An answer of the section is not an answer to another request: its id is the request's.
    Check(!ParseWpdAgentV3Response(ReadFile(fixtures / "calibration-state-guide.response.json"), Expectation::ForCalibration("wd-0911")).ok,
        "an answer for another request id is refused");
}

// ---------------------------------------------------------------------------
// The AF area move (optional, #351, #426): the press MoveAfArea and the answer to `afArea`
// ---------------------------------------------------------------------------

// The fields of a MoveAfArea press after its id, as text so that a test can break one.
std::string AfFields(std::string_view alias = "CAM-A", std::string_view seen = "17", std::string_view width = "640",
    std::string_view height = "424", std::string_view x = "300", std::string_view y = "210") {
    return ",\"cameraAlias\":\"" + std::string(alias) + "\",\"seenFrame\":" + std::string(seen) + ",\"frameWidth\":" +
           std::string(width) + ",\"frameHeight\":" + std::string(height) + ",\"x\":" + std::string(x) + ",\"y\":" + std::string(y);
}

void CheckAfAreaPress(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    const std::string id = PressId(61);
    const WpdAgentV3OptionalParts offered{.af_area = true};

    // The fixed tables are the ones before: the press is outside the eleven presses and the seventeen codes.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the AF area move is outside the fixed tables");
    Check(std::ranges::find(kWpdAgentV3PressNames, "MoveAfArea") == kWpdAgentV3PressNames.end(), "the press table does not hold MoveAfArea");
    Check(std::ranges::find(kWpdAgentV3Presses, Press::MoveAfArea) == kWpdAgentV3Presses.end(), "the press list does not hold MoveAfArea");
    Check(std::ranges::equal(WpdAgentV3PressCodesOf(Press::MoveAfArea), WpdAgentV3PressCodesOf(Press::AutoFocus)) &&
        WpdAgentV3PressCodesOf(Press::MoveAfArea).size() == 4U, "MoveAfArea is refused with the four codes of the focus presses");

    // A request is read with its fields, written back to the same bytes and kept in the payload of the answer.
    const auto request = RecalPressRequest("MoveAfArea", id, AfFields());
    const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, offered);
    Check(parsed.ok, "a MoveAfArea press is read");
    if (parsed.ok) {
        const auto& read = parsed.request;
        Check(read.operation == Operation::Press && read.press == Press::MoveAfArea && read.press_id == id && read.camera_alias == "CAM-A" &&
            read.af_seen_frame == 17U && read.af_frame_width == 640U && read.af_frame_height == 424U && read.af_x == 300U &&
            read.af_y == 210U, "the fields of a MoveAfArea press are read");
        Check(BuildWpdAgentV3Request(read) == request, "a MoveAfArea press round trips to the same bytes");
        const auto payload = WpdAgentV3PressPayloadOf(read);
        Check(payload.press == Press::MoveAfArea && payload.camera_alias == "CAM-A" && payload.af_seen_frame == 17U &&
            payload.af_frame_width == 640U && payload.af_frame_height == 424U && payload.af_x == 300U && payload.af_y == 210U,
            "the payload of the answer repeats the fields");
        const auto answer = BuildWpdAgentV3PressResponse(read.request_id, payload);
        Check(answer.find("\"cameraAlias\":\"CAM-A\",\"seenFrame\":17,\"frameWidth\":640,\"frameHeight\":424,\"x\":300,\"y\":210}") !=
            std::string::npos, "the acceptance repeats the press in the order of the document");
        const auto expectation = Expect(read, aliases);
        const auto received = ParseWpdAgentV3Response(answer, expectation);
        Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance is read and written back");
        // The client holds the answer to the press it sent: another x, another camera or another frame is a violation.
        const auto changed = [&](const std::function<void(WpdAgentV3PressPayload&)>& change) {
            auto other = payload;
            change(other);
            return BuildWpdAgentV3PressResponse(read.request_id, other);
        };
        for (const std::string& other : {changed([](auto& p) { p.af_x = 301U; }), changed([](auto& p) { p.af_y = 211U; }),
                 changed([](auto& p) { p.af_seen_frame = 18U; }), changed([](auto& p) { p.camera_alias = "CAM-B"; }),
                 changed([](auto& p) { p.af_frame_width = 641U; }), changed([](auto& p) { p.af_frame_height = 425U; })}) {
            Check(!ParseWpdAgentV3Response(other, expectation).ok, "an acceptance of another press is a violation");
        }
    }

    // The last pixel of the frame and the smallest frame are inside the frame.
    Check(ParseWpdAgentV3Request(RecalPressRequest("MoveAfArea", id, AfFields("CAM-B", "1", "1", "1", "0", "0")), aliases, false, false,
        false, offered).ok, "the only pixel of a one-pixel frame is inside");
    Check(ParseWpdAgentV3Request(RecalPressRequest("MoveAfArea", id, AfFields("CAM-A", "2147483647", "1024", "1024", "1023", "1023")),
        aliases, false, false, false, offered).ok, "the largest numbers are inside");

    const auto refusal = [&](const std::string& text) {
        const auto result = ParseWpdAgentV3Request(text, aliases, false, false, false, offered);
        return result.ok ? std::optional<Rejection>() : std::optional<Rejection>(result.rejection);
    };
    // The order of the refusals: the press (UnknownPress), the exact keys (UnexpectedField), the types and ranges (InvalidFieldType),
    // the id (InvalidPressId), the alias (UnknownCameraAlias).
    Check(refusal(RecalPressRequest("MoveAfArea", id)) == Rejection::UnexpectedField, "a press without its fields");
    Check(refusal(RecalPressRequest("MoveAfArea", id, AfFields() + ",\"action\":\"open\"")) == Rejection::UnexpectedField,
        "a field that is not of the press");
    Check(refusal(RecalPressRequest("MoveAfArea", id,
        ",\"cameraAlias\":\"CAM-A\",\"seenFrame\":17,\"frameWidth\":640,\"frameHeight\":424,\"y\":210")) == Rejection::UnexpectedField,
        "a press without x");
    Check(refusal(RecalPressRequest("MoveAfArea", id,
        ",\"cameraAlias\":\"CAM-A\",\"seenFrame\":17,\"frameWidth\":640,\"frameHeight\":424,\"x\":1")) == Rejection::UnexpectedField,
        "a press without y");
    Check(refusal(RecalPressRequest("MoveAfArea", id, ",\"seenFrame\":17,\"frameWidth\":640,\"frameHeight\":424,\"x\":1,\"y\":1")) ==
        Rejection::UnexpectedField, "a press without the camera");
    Check(refusal(RecalPressRequest("MoveAfArea", id, AfFields("CAM-A", "17", "640", "424", "1", "1") + ",\"seenSerial\":1")) ==
        Rejection::UnexpectedField, "a press with the serial of another press");
    // The numbers: whole, in range, and the pixel inside the frame. A number outside its range is of the wrong type, as everywhere in v3.
    const std::array<std::array<std::string_view, 5>, 17> numbers{{
        {"0", "640", "424", "1", "1"}, {"-1", "640", "424", "1", "1"}, {"2147483648", "640", "424", "1", "1"},
        {"1.5", "640", "424", "1", "1"}, {"\"17\"", "640", "424", "1", "1"}, {"17", "0", "424", "1", "1"},
        {"17", "1025", "424", "1", "1"}, {"17", "640", "0", "1", "1"}, {"17", "640", "1025", "1", "1"},
        {"17", "640", "424", "640", "1"}, {"17", "640", "424", "1", "424"}, {"17", "640", "424", "-1", "1"},
        {"17", "640", "424", "1", "-1"}, {"17", "640", "424", "1.0", "1"}, {"17", "640", "424", "null", "1"},
        {"17", "640", "424", "true", "1"}, {"17", "640.0", "424", "1", "1"}}};
    for (const auto& n : numbers) {
        Check(refusal(RecalPressRequest("MoveAfArea", id, AfFields("CAM-A", n[0], n[1], n[2], n[3], n[4]))) == Rejection::InvalidFieldType,
            "a number out of its range or of the wrong type", std::string(n[0]) + "/" + std::string(n[1]) + "/" + std::string(n[2]) + "/" +
            std::string(n[3]) + "/" + std::string(n[4]));
    }
    Check(refusal(RecalPressRequest("MoveAfArea", id, ",\"cameraAlias\":7,\"seenFrame\":17,\"frameWidth\":640,\"frameHeight\":424,\"x\":1,\"y\":1")) ==
        Rejection::InvalidFieldType, "a camera alias that is not a string");
    for (const std::string bad : {"short", "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ", "6161616161616161616161616161616"}) {
        Check(refusal(RecalPressRequest("MoveAfArea", bad, AfFields())) == Rejection::InvalidPressId, "a press id that is not valid", bad);
    }
    Check(refusal(RecalPressRequest("MoveAfArea", id, AfFields("CAM-Z"))) == Rejection::UnknownCameraAlias, "an alias that is not registered");
    Check(refusal(RecalPressRequest("MoveAfArea", id, AfFields("cam-a"))) == Rejection::UnknownCameraAlias, "an alias is exact");
    Check(refusal(RecalPressRequest("MoveAfArea", "short", AfFields("CAM-A", "17", "640", "424", "640", "1"))) == Rejection::InvalidFieldType,
        "the types are judged before the id");
    Check(refusal(RecalPressRequest("MoveAfArea", "short", AfFields("CAM-Z"))) == Rejection::InvalidPressId,
        "the id is judged before the alias");
    // Without the part the press is unknown, whatever its fields.
    const auto unknown = ParseWpdAgentV3Request(request, aliases);
    Check(!unknown.ok && unknown.rejection == Rejection::UnknownPress, "an Agent without the AF area does not know the press");
    const auto none_offered = ParseWpdAgentV3Request(RecalPressRequest("MoveAfArea", id, ",\"extra\":1"), aliases);
    Check(!none_offered.ok && none_offered.rejection == Rejection::UnknownPress, "the name is judged before the fields");

    // The writers refuse a value that the reader would refuse: no refused press is sent and no refused answer is written.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::Press;
    built.press = Press::MoveAfArea;
    built.press_id = id;
    built.camera_alias = "CAM-A";
    built.af_seen_frame = 17U;
    built.af_frame_width = 640U;
    built.af_frame_height = 424U;
    built.af_x = 300U;
    built.af_y = 210U;
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete MoveAfArea request is written");
    const auto broken = [&](const std::function<void(WpdAgentV3Request&)>& change) {
        auto copy = built;
        change(copy);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); }) &&
               CalThrows([&] { static_cast<void>(BuildWpdAgentV3PressResponse(copy.request_id, WpdAgentV3PressPayloadOf(copy))); });
    };
    Check(broken([](auto& r) { r.af_seen_frame = 0U; }), "a frame number of zero is not written");
    Check(broken([](auto& r) { r.af_seen_frame = kWpdAgentV3MaxCounter + 1U; }), "a frame number past the limit is not written");
    Check(broken([](auto& r) { r.af_frame_width = 0U; }), "a width of zero is not written");
    Check(broken([](auto& r) { r.af_frame_height = kWpdAgentMaxFrameDimension + 1U; }), "a height past the limit is not written");
    Check(broken([](auto& r) { r.af_x = r.af_frame_width; }), "an x outside the frame is not written");
    Check(broken([](auto& r) { r.af_y = r.af_frame_height; }), "a y outside the frame is not written");
    Check(broken([](auto& r) { r.camera_alias = "CAM-a"; }), "an alias of the wrong shape is not written");
    Check(broken([](auto& r) { r.camera_alias.clear(); }), "a press without a camera is not written");
    auto short_id = built;
    short_id.press_id = "short";
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(short_id)); }), "a press id of the wrong shape is not written");

    // The ledger: a MoveAfArea press goes to the table of the focus presses, with their capacity, and its id is single-use.
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::MoveAfArea, PressId(1)) == Outcome::Fresh && ledger.FocusSize() == 1U && ledger.ControlSize() == 0U &&
        ledger.StepSize() == 0U && ledger.SettingsSize() == 0U, "a MoveAfArea press id goes to the focus table");
    Check(ledger.Remember(Press::FocusNear, PressId(1)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::MoveAfArea, PressId(1)) == Outcome::AlreadySeen, "an id is single-use across the presses");
    Check(ledger.Remember(Press::StartLive, PressId(2)) == Outcome::Fresh && ledger.Remember(Press::MoveAfArea, PressId(2)) == Outcome::AlreadySeen,
        "an id of the control table is not reused");
    for (std::uint32_t i = 0; ledger.FocusSize() < kWpdAgentV3FocusLedgerCapacity; ++i) {
        if (ledger.Remember(Press::MoveAfArea, PressId(1000U + i)) != Outcome::Fresh) break;
    }
    Check(ledger.FocusSize() == kWpdAgentV3FocusLedgerCapacity && ledger.Remember(Press::MoveAfArea, PressId(0x400000U)) == Outcome::TableFull &&
        ledger.Remember(Press::AutoFocus, PressId(0x400001U)) == Outcome::TableFull, "a full focus table refuses the press and the focus presses");
    Check(ledger.Remember(Press::StartLive, PressId(0x400002U)) == Outcome::Fresh, "a full focus table leaves the control table alone");

    // The judgement: the alias is registered, a refusal is one of the four codes, and another code is a failure that is never sent.
    WpdAgentV3PressLedger fresh;
    auto judged = built;
    const auto taken = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted MoveAfArea press is remembered");
    for (const auto code : WpdAgentV3PressCodesOf(Press::MoveAfArea)) {
        judged.press_id = PressId(100U + static_cast<std::uint32_t>(code));
        const auto refused = WpdAgentV3JudgePress(judged, fresh, aliases, [&] { return std::optional<Code>(code); });
        Check(refused.rejection == Rejection::PressNotAllowed && refused.code == code, "a code of the press is sent", WpdAgentV3PressCodeName(code));
        const auto bytes = BuildWpdAgentV3PressAnswer(judged, refused);
        Check(ParseWpdAgentV3Response(bytes, Expect(judged, aliases)).ok, "the refusal with a code of the press is read",
            WpdAgentV3PressCodeName(code));
    }
    judged.press_id = PressId(63);
    const auto wrong = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(Code::CameraHold); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code that is not of the press is not sent");
    judged.press_id = PressId(64);
    judged.camera_alias = "CAM-Z";
    const auto stranger = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(stranger.rejection == Rejection::UnknownCameraAlias && !stranger.IdRemembered(), "an alias that is not registered is refused and not remembered");
    const auto reuse = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(reuse.rejection == Rejection::PressAlreadySeen, "the id of a taken press is refused");
}

// The camera of the `afArea` answer the way the Agent makes it when it has a frame.
WpdAgentV3AfAreaCamera AfCamera(std::string alias, std::uint32_t frame = 17U) {
    WpdAgentV3AfAreaCamera camera;
    camera.alias = std::move(alias);
    camera.frame_number = frame;
    camera.frame_width = 640U;
    camera.frame_height = 424U;
    camera.click_allowed = true;
    camera.status = "Placeholder AF area state";
    camera.reported = WpdAgentV3AfRect{276U, 182U, 88U, 60U};
    camera.requested = WpdAgentV3AfRect{296U, 200U, 88U, 60U};
    return camera;
}

WpdAgentV3AfArea AfAnswer() {
    WpdAgentV3AfArea answer;
    answer.merged_hint = "Placeholder sentence for the merged picture";
    answer.cameras = {AfCamera("CAM-A"), AfCamera("CAM-B", 9U)};
    answer.cameras[1].requested.reset();
    return answer;
}

// A camera that has no frame yet, with the reason that a click is not allowed.
WpdAgentV3AfAreaCamera AfCameraWithoutFrame(std::string alias) {
    WpdAgentV3AfAreaCamera camera;
    camera.alias = std::move(alias);
    camera.click_reason = "Placeholder reason for a click that is not allowed";
    return camera;
}

bool AfWriterRefuses(const WpdAgentV3AfArea& answer) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3AfAreaResponse("wd-8101", answer)); });
}

// Replace the first `from` in `text` (the test breaks one value of an answer the writer made).
std::string AfBreak(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    if (at == std::string::npos) throw std::logic_error("the answer has no such text");
    text.replace(at, from.size(), to);
    return text;
}

void CheckAfAreaAnswer(const std::vector<std::string>& aliases) {
    const std::string id = "wd-8101";
    const auto expectation = Expectation::ForAfArea(id, aliases);

    Check(WpdAgentV3OperationName(Operation::AfArea) == "afArea" && WpdAgentV3OperationFromName("afArea") == Operation::AfArea &&
        WpdAgentV3SuccessCode(Operation::AfArea) == "AfArea" && kWpdAgentV3ResultAfArea == "AfArea" &&
        !WpdAgentV3OperationFromName("AfArea"), "the names of the operation and of its answer");

    // A valid answer is written, read and written back to the same bytes.
    const auto good = AfAnswer();
    Check(CheckWpdAgentV3AfArea(good) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3AfAreaResponse(id, good);
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "AfArea", "an afArea answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3AfArea>(&read.response.payload);
        Check(payload != nullptr && payload->merged_hint == good.merged_hint && payload->cameras.size() == 2U &&
            payload->cameras[0].alias == "CAM-A" && payload->cameras[0].frame_number == 17U &&
            payload->cameras[0].reported == good.cameras[0].reported && payload->cameras[0].requested == good.cameras[0].requested &&
            !payload->cameras[1].requested.has_value(), "the answer is read as it was written");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "an afArea answer round trips to the same bytes");
    }
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForSeamView(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForCalibration(id)).ok,
        "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfArea("wd-8102", aliases)).ok, "an answer for another request id is refused");

    // A camera without a frame: no click, no rectangle, and a reason.
    auto no_frame = AfAnswer();
    no_frame.cameras[1] = AfCameraWithoutFrame("CAM-B");
    Check(!AfWriterRefuses(no_frame) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaResponse(id, no_frame), expectation).ok,
        "a camera without a frame is an answer");
    // A move that runs: the click is not allowed, the line is shown, the requested rectangle stays.
    auto moving = AfAnswer();
    moving.cameras[0].click_allowed = false;
    moving.cameras[0].click_reason = "Placeholder reason for a click that is not allowed";
    moving.cameras[0].line = "Placeholder line while the AF area moves";
    moving.cameras[0].reported.reset();
    Check(!AfWriterRefuses(moving) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaResponse(id, moving), expectation).ok,
        "a camera whose area moves is an answer");

    // The number of cameras and their order: the cameras of hello, once each, in its order.
    auto reversed = AfAnswer();
    std::swap(reversed.cameras[0], reversed.cameras[1]);
    Check(!AfWriterRefuses(reversed) && !ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaResponse(id, reversed), expectation).ok,
        "cameras in another order than hello are a violation");
    auto fewer = AfAnswer();
    fewer.cameras.pop_back();
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaResponse(id, fewer), expectation).ok, "a missing camera is a violation");
    auto stranger = AfAnswer();
    stranger.cameras[1].alias = "CAM-Z";
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaResponse(id, stranger), expectation).ok, "a camera that is not registered is a violation");
    auto twice = AfAnswer();
    twice.cameras[1].alias = "CAM-A";
    Check(AfWriterRefuses(twice), "a camera given twice is not written");
    auto none = AfAnswer();
    none.cameras.clear();
    Check(AfWriterRefuses(none), "an answer without a camera is not written");
    auto many = AfAnswer();
    many.cameras.assign(kWpdAgentMaxCameras + 1U, AfCamera("CAM-A"));
    Check(AfWriterRefuses(many), "more cameras than the limit are not written");

    // The rules that the answer decides alone are refused by the writer.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3AfArea&)>>> breaks{
        {"an empty hint for the merged picture", [](auto& a) { a.merged_hint.clear(); }},
        {"a hint with a time", [](auto& a) { a.merged_hint = "Seen at 10:25"; }},
        {"a hint with a camera alias", [](auto& a) { a.merged_hint = "Use CAM-A instead"; }},
        {"a hint past the byte limit", [](auto& a) { a.merged_hint.assign(kWpdAgentMaxTextBytes + 1U, 'a'); }},
        {"an alias of the wrong shape", [](auto& a) { a.cameras[0].alias = "cam-a"; }},
        {"a frame number past the limit", [](auto& a) { a.cameras[0].frame_number = kWpdAgentV3MaxCounter + 1U; }},
        {"a frame width of zero with a frame", [](auto& a) { a.cameras[0].frame_width = 0U; }},
        {"a frame height past the limit", [](auto& a) { a.cameras[0].frame_height = kWpdAgentMaxFrameDimension + 1U; }},
        {"a size without a frame", [](auto& a) { a.cameras[1] = AfCameraWithoutFrame("CAM-B"); a.cameras[1].frame_width = 1U; }},
        {"a click allowed with a reason", [](auto& a) { a.cameras[0].click_reason = "Placeholder reason"; }},
        {"a click not allowed without a reason", [](auto& a) { a.cameras[0].click_allowed = false; }},
        {"a click allowed without a frame", [](auto& a) { a.cameras[1] = AfCameraWithoutFrame("CAM-B"); a.cameras[1].click_allowed = true; }},
        {"a line with a date", [](auto& a) { a.cameras[0].line = "Moved on 2026-12-09"; }},
        {"a status with a run id", [](auto& a) { a.cameras[0].status = "From run-12-3"; }},
        {"a reported rectangle without a frame", [](auto& a) { a.cameras[1] = AfCameraWithoutFrame("CAM-B"); a.cameras[1].reported = WpdAgentV3AfRect{0U, 0U, 1U, 1U}; }},
        {"a rectangle of zero width", [](auto& a) { a.cameras[0].reported = WpdAgentV3AfRect{1U, 1U, 0U, 5U}; }},
        {"a rectangle of zero height", [](auto& a) { a.cameras[0].requested = WpdAgentV3AfRect{1U, 1U, 5U, 0U}; }},
        {"a rectangle past the right edge", [](auto& a) { a.cameras[0].reported = WpdAgentV3AfRect{600U, 1U, 41U, 5U}; }},
        {"a rectangle past the bottom edge", [](auto& a) { a.cameras[0].requested = WpdAgentV3AfRect{1U, 420U, 5U, 5U}; }},
        {"a rectangle that starts outside", [](auto& a) { a.cameras[0].reported = WpdAgentV3AfRect{640U, 1U, 1U, 1U}; }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = AfAnswer();
        change(answer);
        Check(CheckWpdAgentV3AfArea(answer) != nullptr && AfWriterRefuses(answer), "the writer refuses", name);
    }
    // A rectangle that ends exactly on the edge is inside.
    auto edge = AfAnswer();
    edge.cameras[0].reported = WpdAgentV3AfRect{552U, 364U, 88U, 60U};
    Check(CheckWpdAgentV3AfArea(edge) == nullptr && !AfWriterRefuses(edge), "a rectangle that ends on the last pixel is inside");

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", AfBreak(bytes, "\"mergedHint\"", "\"extra\":1,\"mergedHint\"")},
        {"an unknown field of a camera", AfBreak(bytes, "\"alias\":\"CAM-A\"", "\"extra\":1,\"alias\":\"CAM-A\"")},
        {"an unknown field of the click", AfBreak(bytes, "\"allowed\":true", "\"extra\":1,\"allowed\":true")},
        {"a frame number as a string", AfBreak(bytes, "\"frameNumber\":17", "\"frameNumber\":\"17\"")},
        {"a negative frame number", AfBreak(bytes, "\"frameNumber\":17", "\"frameNumber\":-1")},
        {"a fractional width", AfBreak(bytes, "\"frameWidth\":640", "\"frameWidth\":640.5")},
        {"a click flag that is not a boolean", AfBreak(bytes, "\"allowed\":true", "\"allowed\":1")},
        {"a rectangle with a missing edge", AfBreak(bytes, "\"x\":276,", "")},
        {"a rectangle with a negative edge", AfBreak(bytes, "\"x\":276", "\"x\":-276")},
        {"a rectangle past the frame", AfBreak(bytes, "\"x\":276", "\"x\":600")},
        {"a reported rectangle that is not an object", AfBreak(bytes, "\"reported\":{\"x\":276,\"y\":182,\"width\":88,\"height\":60}", "\"reported\":0")},
        {"a status that is not a string", AfBreak(bytes, "\"status\":\"Placeholder AF area state\"", "\"status\":5")},
        {"a hint that is not a string", AfBreak(bytes, "\"mergedHint\":\"Placeholder sentence for the merged picture\"", "\"mergedHint\":null")},
        {"an empty hint", AfBreak(bytes, "\"mergedHint\":\"Placeholder sentence for the merged picture\"", "\"mergedHint\":\"\"")},
        {"a click allowed with a reason", AfBreak(bytes, "\"reason\":\"\"", "\"reason\":\"Placeholder reason\"")},
        {"a status with a camera alias", AfBreak(bytes, "Placeholder AF area state", "Placeholder CAM-A state")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. The operation has no press
    // and no camera, so a refusal of another operation is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }

    // The operation takes no field: it is read with an empty payload only.
    const WpdAgentV3OptionalParts offered{.af_area = true};
    Check(ParseWpdAgentV3Request(RecalOperationRequest("afArea", "{}"), aliases, false, false, false, offered).ok,
        "the operation is read with an empty payload");
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("afArea", "{\"cameraAlias\":\"CAM-A\"}"), aliases, false, false, false, offered);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a camera selector is refused");
}

// The samples of the section `afArea` of the index (#351, #426): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckAfAreaSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("afArea").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::AfArea) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::AfArea) &&
        section.at("press").string == WpdAgentV3PressName(Press::MoveAfArea), "afArea index names");
    std::vector<std::string_view> own_codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::MoveAfArea)) own_codes.push_back(WpdAgentV3PressCodeName(code));
    Check(std::ranges::equal(Strings(section.at("pressNotAllowedCodes")), own_codes), "afArea index codes");
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "afArea index limit", key);
    };
    limit("maxCameras", kWpdAgentMaxCameras);
    limit("maxFrameDimension", kWpdAgentMaxFrameDimension);
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the part.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the AF area move is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("af-area", 0) != 0U, "the afArea samples are not among the cases", item.object.at("id").string);
    }
    for (const auto press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string, "the press table of hello does not hold MoveAfArea", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("MoveAfArea") == std::string::npos && hello.find("afArea") == std::string::npos, "hello does not name the AF area");

    // Every afArea file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("af-area") && !name.starts_with("af-area-joined") && !name.starts_with("af-area-marks")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the afArea files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    const WpdAgentV3PressPayload stand_in{.press = Press::MoveAfArea, .press_id = PressId(1)};
    std::set<std::string> ids;
    std::set<std::string> codes;
    std::set<std::string> refused_results;
    std::size_t states = 0, read_refusals = 0, press_accepts = 0, press_refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "afArea sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const bool is_press = fields.at("operation").string == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, WpdAgentV3OptionalParts{.af_area = offered});
            const std::string result_code = fields.at("resultCode").string;

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto expectation = is_press ? Expectation::ForPress(parsed.request_id, stand_in)
                                                  : Expectation::ForAfArea(parsed.request_id, aliases);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                (is_press ? press_refusals : read_refusals) += 1;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind != "refuse" || result_code == "PressNotAllowed" || result_code == "PressAlreadySeen", id,
                "a refused request that is read is refused by the session or the ledger");
            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);

            if (!is_press) {
                Check(kind == "accept" && received.ok, id, received.violation);
                if (!received.ok) continue;
                ++states;
                Check(received.response.success && received.response.result_code == result_code, id, "response code");
                Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                const auto* af_area = std::get_if<WpdAgentV3AfArea>(&received.response.payload);
                Check(af_area != nullptr && CheckWpdAgentV3AfArea(*af_area) == nullptr, id, "the answer passes the check");
                Check(!ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id,
                    "the answer is not the answer of another operation");
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::MoveAfArea, id, "the press is a MoveAfArea");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (const auto after = fields.find("after"); after != fields.end()) {
                for (const auto& predecessor : Strings(after->second)) {
                    const auto before = std::ranges::find_if(section.at("cases").array, [&](const JsonValue& row) {
                        return row.object.at("id").string == predecessor;
                    });
                    if (before == section.at("cases").array.end()) throw std::logic_error("unknown fixture predecessor");
                    const auto prior = ParseWpdAgentV3Request(ReadFile(fixtures / before->object.at("request").string), aliases,
                        false, false, false, WpdAgentV3OptionalParts{.af_area = true});
                    if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                    bool prior_refused = true;
                    Check(JudgeRecalibration(prior.request, ledger, aliases, std::nullopt, prior_refused) ==
                        Compact(ReadFile(fixtures / before->object.at("response").string)) && !prior_refused, id, "predecessor judgment");
                }
            }
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(received.response.success && result_code == "PressAccepted" && repeated != nullptr &&
                    repeated->press == Press::MoveAfArea && repeated->camera_alias == parsed.request.camera_alias &&
                    repeated->af_seen_frame == parsed.request.af_seen_frame && repeated->af_frame_width == parsed.request.af_frame_width &&
                    repeated->af_frame_height == parsed.request.af_frame_height && repeated->af_x == parsed.request.af_x &&
                    repeated->af_y == parsed.request.af_y, id, "the acceptance repeats the press");
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            const auto code = fields.find("code");
            const std::optional<Code> session_refusal = code == fields.end() ? std::nullopt : WpdAgentV3PressCodeFromName(code->second.string);
            Check(code == fields.end() || session_refusal.has_value(), id, "the code of the sample is a code");
            Check(JudgeRecalibration(parsed.request, ledger, aliases, session_refusal, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code, id, "the refusal is read");
            if (code != fields.end()) {
                Check(result_code == "PressNotAllowed", id, "only PressNotAllowed has a code");
                const auto* payload = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
                Check(payload != nullptr && payload->code == session_refusal, id, "the code is read");
                codes.insert(code->second.string);
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 2U && read_refusals == 2U && press_accepts == 2U && press_refusals == 12U, "afArea sample counts",
        std::to_string(states) + "/" + std::to_string(read_refusals) + "/" + std::to_string(press_accepts) + "/" +
        std::to_string(press_refusals));
    Check(codes.size() == own_codes.size(), "every code of the press has a refusal");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen",
             "PressNotAllowed", "UnsupportedOperation", "UnknownCameraAlias"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}


// ---------------------------------------------------------------------------
// The AF frame move from the joined picture (optional, #442): the press MoveAfAreaJoined and the answer to `afAreaJoined`. The press
// FocusAfterJoinedMove (the second click of a double click) was withdrawn in #444 and removed in #456: its name is an unknown press.
// ---------------------------------------------------------------------------

// The fields of a MoveAfAreaJoined press after its id, as text so that a test can break one. No camera is named.
std::string JoinedFields(std::string_view seen_frame = "21", std::string_view seen_serial = "5", std::string_view width = "960",
    std::string_view height = "400", std::string_view x = "480", std::string_view y = "200") {
    return ",\"seenFrame\":" + std::string(seen_frame) + ",\"seenSerial\":" + std::string(seen_serial) + ",\"frameWidth\":" +
           std::string(width) + ",\"frameHeight\":" + std::string(height) + ",\"x\":" + std::string(x) + ",\"y\":" + std::string(y);
}

constexpr WpdAgentV3OptionalParts kJoinedParts{.af_area_joined = true};

void CheckAfAreaJoinedPress(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    const std::string id = PressId(81);
    const WpdAgentV3OptionalParts move_only{.af_area_joined = true};

    // The fixed tables are the ones before: the press is outside the eleven presses and the seventeen codes, and it is refused with the
    // four codes of the focus presses.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the joined AF area is outside the fixed tables");
    for (const std::string_view name : {"MoveAfAreaJoined", "FocusAfterJoinedMove"}) {
        Check(std::ranges::find(kWpdAgentV3PressNames, name) == kWpdAgentV3PressNames.end(), "the press table does not hold the press", name);
    }
    Check(std::ranges::find(kWpdAgentV3Presses, Press::MoveAfAreaJoined) == kWpdAgentV3Presses.end(), "the press list does not hold it");
    for (const auto press : {Press::MoveAfAreaJoined}) {
        Check(std::ranges::equal(WpdAgentV3PressCodesOf(press), WpdAgentV3PressCodesOf(Press::AutoFocus)) &&
            WpdAgentV3PressCodesOf(press).size() == 4U, "the press is refused with the four codes of the focus presses");
    }
    Check(WpdAgentV3PressName(Press::MoveAfAreaJoined) == "MoveAfAreaJoined" &&
        WpdAgentV3PressFromName("MoveAfAreaJoined") == Press::MoveAfAreaJoined &&
        !WpdAgentV3PressFromName("FocusAfterJoinedMove") &&
        !WpdAgentV3PressFromName("moveAfAreaJoined") && !WpdAgentV3PressFromName("focusAfterJoinedMove"), "the press names are exact, and the removed press has no name");
    Check(WpdAgentV3OperationName(Operation::AfAreaJoined) == "afAreaJoined" && WpdAgentV3OperationFromName("afAreaJoined") == Operation::AfAreaJoined &&
        WpdAgentV3SuccessCode(Operation::AfAreaJoined) == "AfAreaJoined" && kWpdAgentV3ResultAfAreaJoined == "AfAreaJoined" &&
        !WpdAgentV3OperationFromName("AfAreaJoined"), "the names of the operation and of its answer");
    // The enum values of the others stay: the new one is appended at the end.
    Check(static_cast<std::size_t>(Press::CaptureOne) == kWpdAgentV3Presses.size() + 4U &&
        static_cast<std::size_t>(Press::MoveAfAreaJoined) == kWpdAgentV3Presses.size() + 5U, "the new press follows CaptureOne");

    // The first press: read with its fields, written back to the same bytes and kept in the payload of the answer.
    const auto request = RecalPressRequest("MoveAfAreaJoined", id, JoinedFields());
    const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, move_only);
    Check(parsed.ok, "a MoveAfAreaJoined press is read");
    if (parsed.ok) {
        const auto& read = parsed.request;
        Check(read.operation == Operation::Press && read.press == Press::MoveAfAreaJoined && read.press_id == id && read.camera_alias.empty() &&
            read.af_seen_frame == 21U && read.af_joined_seen_serial == 5U && read.af_frame_width == 960U && read.af_frame_height == 400U &&
            read.af_x == 480U && read.af_y == 200U, "the fields of a MoveAfAreaJoined press are read");
        Check(BuildWpdAgentV3Request(read) == request, "a MoveAfAreaJoined press round trips to the same bytes");
        const auto payload = WpdAgentV3PressPayloadOf(read);
        Check(payload.press == Press::MoveAfAreaJoined && payload.af_seen_frame == 21U && payload.af_joined_seen_serial == 5U &&
            payload.af_frame_width == 960U && payload.af_frame_height == 400U && payload.af_x == 480U && payload.af_y == 200U,
            "the payload of the answer repeats the fields");
        const auto answer = BuildWpdAgentV3PressResponse(read.request_id, payload);
        Check(answer.find("\"seenFrame\":21,\"seenSerial\":5,\"frameWidth\":960,\"frameHeight\":400,\"x\":480,\"y\":200}") != std::string::npos &&
            answer.find("cameraAlias") == std::string::npos, "the acceptance repeats the press in the order of the document, with no camera");
        const auto expectation = Expect(read, aliases);
        const auto received = ParseWpdAgentV3Response(answer, expectation);
        Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance is read and written back");
        // The client holds the answer to the press it sent: another number is a violation.
        const auto changed = [&](const std::function<void(WpdAgentV3PressPayload&)>& change) {
            auto other = payload;
            change(other);
            return BuildWpdAgentV3PressResponse(read.request_id, other);
        };
        for (const std::string& other : {changed([](auto& p) { p.af_x = 481U; }), changed([](auto& p) { p.af_y = 201U; }),
                 changed([](auto& p) { p.af_seen_frame = 22U; }), changed([](auto& p) { p.af_joined_seen_serial = 6U; }),
                 changed([](auto& p) { p.af_frame_width = 961U; }), changed([](auto& p) { p.af_frame_height = 401U; })}) {
            Check(!ParseWpdAgentV3Response(other, expectation).ok, "an acceptance of another press is a violation");
        }
    }

    // The second press of a double click was removed (#456): its name is an unknown press, with the part of the first press and with every
    // other part, whatever fields it carries. Nothing is read of it and nothing is sent for it.
    const auto focus_request = RecalPressRequest("FocusAfterJoinedMove", id);
    for (const WpdAgentV3OptionalParts& offered : {kJoinedParts, move_only, WpdAgentV3OptionalParts{.af_area = true, .calibration = true, .one_camera_capture = true,
             .af_area_joined = true, .af_area_marks = true, .result_adjust = true, .result_preview = true, .result_dismiss = true, .sends_ended = true,
             .composite_overlap = true}}) {
        const auto focus = ParseWpdAgentV3Request(focus_request, aliases, true, true, true, offered);
        Check(!focus.ok && focus.rejection == Rejection::UnknownPress, "the removed second press is an unknown press");
    }

    // The limits of the numbers are inside.
    Check(ParseWpdAgentV3Request(RecalPressRequest("MoveAfAreaJoined", id, JoinedFields("1", "0", "1", "1", "0", "0")), aliases, false, false,
        false, move_only).ok, "the only pixel of a one-pixel picture is inside");
    const auto largest = ParseWpdAgentV3Request(RecalPressRequest("MoveAfAreaJoined", id,
        JoinedFields("2147483647", "9007199254740991", "1024", "1024", "1023", "1023")), aliases, false, false, false, move_only);
    Check(largest.ok && largest.request.af_joined_seen_serial == 9007199254740991ULL &&
        BuildWpdAgentV3Request(largest.request).find("9007199254740991") != std::string::npos, "the largest numbers are inside and the serial keeps 53 bits");

    const auto refusal = [&](const std::string& text) {
        const auto result = ParseWpdAgentV3Request(text, aliases, false, false, false, kJoinedParts);
        return result.ok ? std::optional<Rejection>() : std::optional<Rejection>(result.rejection);
    };
    // The order of the refusals: the press (UnknownPress), the exact keys (UnexpectedField), the types and ranges (InvalidFieldType),
    // the id (InvalidPressId). The press names no camera, so there is no UnknownCameraAlias.
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id)) == Rejection::UnexpectedField, "a press without its fields");
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id, JoinedFields() + ",\"action\":\"open\"")) == Rejection::UnexpectedField,
        "a field that is not of the press");
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id, ",\"cameraAlias\":\"CAM-A\"" + JoinedFields())) == Rejection::UnexpectedField,
        "a camera alias is not a field of the press");
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id,
        ",\"seenFrame\":21,\"seenSerial\":5,\"frameWidth\":960,\"frameHeight\":400,\"y\":200")) == Rejection::UnexpectedField, "a press without x");
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id,
        ",\"seenFrame\":21,\"seenSerial\":5,\"frameWidth\":960,\"frameHeight\":400,\"x\":1")) == Rejection::UnexpectedField, "a press without y");
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", id,
        ",\"seenFrame\":21,\"frameWidth\":960,\"frameHeight\":400,\"x\":1,\"y\":1")) == Rejection::UnexpectedField, "a press without the serial");
    Check(refusal(RecalPressRequest("FocusAfterJoinedMove", id, ",\"cameraAlias\":\"CAM-A\"")) == Rejection::UnknownPress,
        "the removed second press with a field is unknown, not an unexpected field");
    Check(refusal(RecalPressRequest("FocusAfterJoinedMove", id, JoinedFields())) == Rejection::UnknownPress,
        "the removed second press with the fields of the first is unknown");
    const std::array<std::array<std::string_view, 6>, 22> numbers{{
        {"0", "5", "960", "400", "1", "1"}, {"-1", "5", "960", "400", "1", "1"}, {"2147483648", "5", "960", "400", "1", "1"},
        {"1.5", "5", "960", "400", "1", "1"}, {"\"21\"", "5", "960", "400", "1", "1"},
        {"21", "-1", "960", "400", "1", "1"}, {"21", "9007199254740992", "960", "400", "1", "1"}, {"21", "5.0", "960", "400", "1", "1"},
        {"21", "\"5\"", "960", "400", "1", "1"}, {"21", "1e3", "960", "400", "1", "1"}, {"21", "null", "960", "400", "1", "1"},
        {"21", "5", "0", "400", "1", "1"}, {"21", "5", "1025", "400", "1", "1"}, {"21", "5", "960", "0", "1", "1"},
        {"21", "5", "960", "1025", "1", "1"}, {"21", "5", "960", "400", "960", "1"}, {"21", "5", "960", "400", "1", "400"},
        {"21", "5", "960", "400", "-1", "1"}, {"21", "5", "960", "400", "1", "-1"}, {"21", "5", "960", "400", "1.0", "1"},
        {"21", "5", "960", "400", "null", "1"}, {"21", "5", "960.0", "400", "1", "1"}}};
    for (const auto& n : numbers) {
        Check(refusal(RecalPressRequest("MoveAfAreaJoined", id, JoinedFields(n[0], n[1], n[2], n[3], n[4], n[5]))) == Rejection::InvalidFieldType,
            "a number out of its range or of the wrong type", std::string(n[0]) + "/" + std::string(n[1]) + "/" + std::string(n[2]) + "/" +
            std::string(n[3]) + "/" + std::string(n[4]) + "/" + std::string(n[5]));
    }
    for (const std::string bad : {"short", "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ", "6262626262626262626262626262626"}) {
        Check(refusal(RecalPressRequest("MoveAfAreaJoined", bad, JoinedFields())) == Rejection::InvalidPressId, "a press id that is not valid", bad);
        Check(refusal(RecalPressRequest("FocusAfterJoinedMove", bad)) == Rejection::UnknownPress, "a removed second press is unknown before its id is read", bad);
    }
    Check(refusal(RecalPressRequest("MoveAfAreaJoined", "short", JoinedFields("21", "5", "960", "400", "960", "1"))) == Rejection::InvalidFieldType,
        "the types are judged before the id");
    // Without the part the press is unknown, whatever its fields; the other parts do not open it.
    for (const auto& [name, text] : {std::pair<std::string_view, std::string>{"MoveAfAreaJoined", request}}) {
        const auto unknown = ParseWpdAgentV3Request(text, aliases);
        Check(!unknown.ok && unknown.rejection == Rejection::UnknownPress, "an Agent without the joined AF area does not know the press", name);
        const auto flags_only = ParseWpdAgentV3Request(text, aliases, true, true, true);
        Check(!flags_only.ok && flags_only.rejection == Rejection::UnknownPress, "the three flags do not open the press", name);
        for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
                 WpdAgentV3OptionalParts{.one_camera_capture = true}}) {
            const auto wrong = ParseWpdAgentV3Request(text, aliases, false, false, false, other);
            Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "another part does not open the press", name);
        }
    }
    const auto none_offered = ParseWpdAgentV3Request(RecalPressRequest("MoveAfAreaJoined", id, ",\"extra\":1"), aliases);
    Check(!none_offered.ok && none_offered.rejection == Rejection::UnknownPress, "the name is judged before the fields");
    // The per-camera press and the joined press do not open each other.
    const auto per_camera = RecalPressRequest("MoveAfArea", id, AfFields());
    Check(!ParseWpdAgentV3Request(per_camera, aliases, false, false, false, kJoinedParts).ok, "the joined part does not open MoveAfArea");
    Check(!ParseWpdAgentV3Request(request, aliases, false, false, false, WpdAgentV3OptionalParts{.af_area = true}).ok, "the AF area part does not open the joined press");

    // The operation takes no field and is opened by its own part only.
    const auto operation = RecalOperationRequest("afAreaJoined", "{}");
    const auto read_operation = ParseWpdAgentV3Request(operation, aliases, false, false, false, move_only);
    Check(read_operation.ok && read_operation.request.operation == Operation::AfAreaJoined && BuildWpdAgentV3Request(read_operation.request) == operation,
        "the operation is read and round trips to the same bytes");
    const auto no_part = ParseWpdAgentV3Request(operation, aliases);
    Check(!no_part.ok && no_part.rejection == Rejection::UnsupportedOperation, "an Agent without the joined AF area does not know the operation");
    Check(!ParseWpdAgentV3Request(operation, aliases, true, true, true, WpdAgentV3OptionalParts{.af_area = true, .calibration = true, .one_camera_capture = true}).ok,
        "the other parts do not open the operation");
    Check(!ParseWpdAgentV3Request(RecalOperationRequest("afArea", "{}"), aliases, false, false, false, move_only).ok,
        "the joined part does not open afArea");
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("afAreaJoined", "{\"cameraAlias\":\"CAM-A\"}"), aliases, false, false, false, move_only);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a camera selector is refused");

    // The writers refuse a value that the reader would refuse.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::Press;
    built.press = Press::MoveAfAreaJoined;
    built.press_id = id;
    built.af_seen_frame = 21U;
    built.af_joined_seen_serial = 5U;
    built.af_frame_width = 960U;
    built.af_frame_height = 400U;
    built.af_x = 480U;
    built.af_y = 200U;
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete MoveAfAreaJoined request is written");
    const auto broken = [&](const std::function<void(WpdAgentV3Request&)>& change) {
        auto copy = built;
        change(copy);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); }) &&
               CalThrows([&] { static_cast<void>(BuildWpdAgentV3PressResponse(copy.request_id, WpdAgentV3PressPayloadOf(copy))); });
    };
    Check(broken([](auto& r) { r.af_seen_frame = 0U; }), "a frame number of zero is not written");
    Check(broken([](auto& r) { r.af_seen_frame = kWpdAgentV3MaxCounter + 1U; }), "a frame number past the limit is not written");
    Check(broken([](auto& r) { r.af_joined_seen_serial = kWpdAgentV3MaxJoinedSerial + 1U; }), "a serial past 2^53 - 1 is not written");
    Check(broken([](auto& r) { r.af_frame_width = 0U; }), "a width of zero is not written");
    Check(broken([](auto& r) { r.af_frame_height = kWpdAgentV3MaxJoinedFrameDimension + 1U; }), "a height past the limit is not written");
    Check(broken([](auto& r) { r.af_x = r.af_frame_width; }), "an x outside the picture is not written");
    Check(broken([](auto& r) { r.af_y = r.af_frame_height; }), "a y outside the picture is not written");
    auto short_id = built;
    short_id.press_id = "short";
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(short_id)); }), "a press id of the wrong shape is not written");
    // The ledger: the press goes to the table of the focus presses, with their capacity, and an id is single-use.
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::MoveAfAreaJoined, PressId(1)) == Outcome::Fresh && ledger.FocusSize() == 1U && ledger.ControlSize() == 0U &&
        ledger.StepSize() == 0U && ledger.SettingsSize() == 0U, "a MoveAfAreaJoined press id goes to the focus table");
    Check(ledger.Remember(Press::MoveAfArea, PressId(2)) == Outcome::Fresh && ledger.FocusSize() == 2U && ledger.ControlSize() == 0U,
        "a MoveAfArea press id goes to the focus table beside it");
    Check(ledger.Remember(Press::FocusNear, PressId(1)) == Outcome::AlreadySeen && ledger.Remember(Press::MoveAfArea, PressId(2)) == Outcome::AlreadySeen &&
        ledger.Remember(Press::MoveAfAreaJoined, PressId(1)) == Outcome::AlreadySeen, "an id is single-use across the presses");
    Check(ledger.Remember(Press::StartLive, PressId(3)) == Outcome::Fresh && ledger.Remember(Press::MoveAfAreaJoined, PressId(3)) == Outcome::AlreadySeen,
        "an id of the control table is not reused");
    for (std::uint32_t i = 0; ledger.FocusSize() < kWpdAgentV3FocusLedgerCapacity; ++i) {
        if (ledger.Remember(Press::MoveAfAreaJoined, PressId(1000U + i)) != Outcome::Fresh) break;
    }
    Check(ledger.FocusSize() == kWpdAgentV3FocusLedgerCapacity && ledger.Remember(Press::MoveAfAreaJoined, PressId(0x400000U)) == Outcome::TableFull &&
        ledger.Remember(Press::AutoFocus, PressId(0x400001U)) == Outcome::TableFull, "a full focus table refuses the press and the focus presses");
    Check(ledger.Remember(Press::StartLive, PressId(0x400002U)) == Outcome::Fresh, "a full focus table leaves the control table alone");

    // The judgement: no camera is looked up; a refusal is one of the four codes, and another code is a failure that is never sent.
    WpdAgentV3PressLedger fresh;
    auto judged = built;
    const auto taken = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted MoveAfAreaJoined press is remembered");
    for (const auto press : {Press::MoveAfAreaJoined}) {
        judged.press = press;
        for (const auto code : WpdAgentV3PressCodesOf(press)) {
            judged.press_id = PressId(100U + static_cast<std::uint32_t>(code));
            const auto refused = WpdAgentV3JudgePress(judged, fresh, aliases, [&] { return std::optional<Code>(code); });
            Check(refused.rejection == Rejection::PressNotAllowed && refused.code == code, "a code of the press is sent", WpdAgentV3PressCodeName(code));
            const auto bytes = BuildWpdAgentV3PressAnswer(judged, refused);
            Check(ParseWpdAgentV3Response(bytes, Expect(judged, aliases)).ok, "the refusal with a code of the press is read", WpdAgentV3PressCodeName(code));
        }
    }
    judged.press = Press::MoveAfAreaJoined;
    judged.press_id = PressId(63);
    const auto wrong = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(Code::CameraHold); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code that is not of the press is not sent");
    const auto reuse = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(reuse.rejection == Rejection::PressAlreadySeen, "the id of a taken press is refused");
}

// The camera of the `afAreaJoined` answer the way the Agent makes it when it has a picture.
WpdAgentV3AfAreaJoinedCamera JoinedCamera(std::string alias, std::optional<WpdAgentV3AfRect> reported, std::optional<bool> mark) {
    WpdAgentV3AfAreaJoinedCamera camera;
    camera.alias = std::move(alias);
    camera.reported = reported;
    camera.focus_mark = mark;
    return camera;
}

WpdAgentV3AfAreaJoinedAnswer JoinedAnswer() {
    WpdAgentV3AfAreaJoinedAnswer answer;
    answer.frame_number = 21U;
    answer.placement_serial = 5U;
    answer.frame_width = 960U;
    answer.frame_height = 400U;
    answer.click.allowed = true;
    answer.focus.allowed = true;
    answer.requested = WpdAgentV3AfRect{480U, 180U, 96U, 64U};
    answer.cameras = {JoinedCamera("CAM-A", WpdAgentV3AfRect{300U, 150U, 96U, 64U}, true),
        JoinedCamera("CAM-B", WpdAgentV3AfRect{640U, 160U, 96U, 64U}, false)};
    return answer;
}

// An answer with no picture: the numbers are 0, no press is allowed, nothing is placed.
WpdAgentV3AfAreaJoinedAnswer JoinedAnswerWithoutPicture() {
    WpdAgentV3AfAreaJoinedAnswer answer;
    answer.click.reason = "Placeholder reason for a picture that is not there yet";
    answer.focus.reason = "Placeholder reason for a picture that is not there yet";
    answer.cameras = {JoinedCamera("CAM-A", std::nullopt, std::nullopt), JoinedCamera("CAM-B", std::nullopt, std::nullopt)};
    return answer;
}

bool JoinedWriterRefuses(const WpdAgentV3AfAreaJoinedAnswer& answer) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3AfAreaJoinedResponse("wd-8301", answer)); });
}

void CheckAfAreaJoinedAnswer(const std::vector<std::string>& aliases) {
    const std::string id = "wd-8301";
    const auto expectation = Expectation::ForAfAreaJoined(id, aliases);

    // A valid answer is written, read and written back to the same bytes.
    const auto good = JoinedAnswer();
    Check(CheckWpdAgentV3AfAreaJoined(good) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3AfAreaJoinedResponse(id, good);
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "AfAreaJoined", "an afAreaJoined answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3AfAreaJoinedAnswer>(&read.response.payload);
        Check(payload != nullptr && payload->frame_number == 21U && payload->placement_serial == 5U && payload->frame_width == 960U &&
            payload->frame_height == 400U && payload->click == good.click && payload->focus == good.focus && payload->line == good.line &&
            payload->requested == good.requested && payload->cameras.size() == 2U && payload->cameras[0].alias == "CAM-A" &&
            payload->cameras[0].reported == good.cameras[0].reported && payload->cameras[0].focus_mark == std::optional<bool>(true) &&
            payload->cameras[1].focus_mark == std::optional<bool>(false), "the answer is read as it was written");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "an afAreaJoined answer round trips to the same bytes");
    }
    Check(bytes.find("\"reported\":{\"x\":300,\"y\":150,\"width\":96,\"height\":64},\"focusMark\":true,\"line\":\"\",\"reason\":\"\"}") != std::string::npos,
        "the focus mark follows the reported rectangle in each camera");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfArea(id, aliases)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForSeamView(id)).ok,
        "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaJoined("wd-8302", aliases)).ok, "an answer for another request id is refused");

    // The three values of the focus mark, and a camera without a frame on the picture.
    auto marks = JoinedAnswer();
    marks.cameras[0].focus_mark.reset();
    Check(!JoinedWriterRefuses(marks) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, marks), expectation).ok &&
        BuildWpdAgentV3AfAreaJoinedResponse(id, marks).find("\"focusMark\":null") != std::string::npos, "a camera whose mark is not known is an answer");
    auto one_side = JoinedAnswer();
    one_side.cameras[1] = JoinedCamera("CAM-B", std::nullopt, std::nullopt);
    one_side.cameras[1].reason = "Placeholder reason for a camera that has no frame on this place";
    one_side.focus.allowed = false;
    one_side.focus.reason = "Placeholder reason for AF that is not offered";
    Check(!JoinedWriterRefuses(one_side) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, one_side), expectation).ok,
        "an answer in which only one camera is placed is an answer");
    // A move that runs: neither press is allowed, the line is shown.
    auto busy = JoinedAnswer();
    busy.click.allowed = false;
    busy.click.reason = "Placeholder reason for a press that is not allowed";
    busy.focus = busy.click;
    busy.line = "Placeholder line while the AF frames move";
    Check(!JoinedWriterRefuses(busy) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, busy), expectation).ok, "a move that runs is an answer");
    // No picture: the numbers are 0.
    const auto empty = JoinedAnswerWithoutPicture();
    Check(CheckWpdAgentV3AfAreaJoined(empty) == nullptr && !JoinedWriterRefuses(empty) &&
        ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, empty), expectation).ok, "an answer without a picture is an answer");

    // The cameras: the cameras of hello, once each, in its order.
    auto reversed = JoinedAnswer();
    std::swap(reversed.cameras[0], reversed.cameras[1]);
    Check(!JoinedWriterRefuses(reversed) && !ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, reversed), expectation).ok,
        "cameras in another order than hello are a violation");
    auto fewer = JoinedAnswer();
    fewer.cameras.pop_back();
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, fewer), expectation).ok, "a missing camera is a violation");
    auto stranger = JoinedAnswer();
    stranger.cameras[1].alias = "CAM-Z";
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaJoinedResponse(id, stranger), expectation).ok, "a camera that is not registered is a violation");
    auto twice = JoinedAnswer();
    twice.cameras[1].alias = "CAM-A";
    Check(JoinedWriterRefuses(twice), "a camera given twice is not written");
    auto none = JoinedAnswer();
    none.cameras.clear();
    Check(JoinedWriterRefuses(none), "an answer without a camera is not written");
    auto many = JoinedAnswer();
    many.cameras.assign(kWpdAgentMaxCameras + 1U, JoinedCamera("CAM-A", std::nullopt, std::nullopt));
    Check(JoinedWriterRefuses(many), "more cameras than the limit are not written");

    // The rules that the answer decides alone are refused by the writer.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3AfAreaJoinedAnswer&)>>> breaks{
        {"a frame number past the limit", [](auto& a) { a.frame_number = kWpdAgentV3MaxCounter + 1U; }},
        {"a serial past 2^53 - 1", [](auto& a) { a.placement_serial = kWpdAgentV3MaxJoinedSerial + 1U; }},
        {"a width of zero with a picture", [](auto& a) { a.frame_width = 0U; }},
        {"a width past the limit", [](auto& a) { a.frame_width = kWpdAgentV3MaxJoinedFrameDimension + 1U; }},
        {"a height of zero with a picture", [](auto& a) { a.frame_height = 0U; }},
        {"a height past the limit", [](auto& a) { a.frame_height = kWpdAgentV3MaxJoinedFrameDimension + 1U; }},
        {"a size without a picture", [](auto& a) { a = JoinedAnswerWithoutPicture(); a.frame_width = 1U; }},
        {"a serial without a picture", [](auto& a) { a = JoinedAnswerWithoutPicture(); a.placement_serial = 1U; }},
        {"a click allowed with a reason", [](auto& a) { a.click.reason = "Placeholder reason"; }},
        {"a click not allowed without a reason", [](auto& a) { a.click.allowed = false; }},
        {"a click allowed without a picture", [](auto& a) { a = JoinedAnswerWithoutPicture(); a.click = WpdAgentV3AfClick{true, ""}; }},
        {"a focus allowed with a reason", [](auto& a) { a.focus.reason = "Placeholder reason"; }},
        {"a focus not allowed without a reason", [](auto& a) { a.focus.allowed = false; }},
        {"a reason with a camera alias", [](auto& a) { a.click = WpdAgentV3AfClick{false, "Use CAM-A instead"}; }},
        {"a reason with a time", [](auto& a) { a.focus = WpdAgentV3AfClick{false, "Seen at 10:25"}; }},
        {"a line with a date", [](auto& a) { a.line = "Moved on 2026-12-09"; }},
        {"a line past the byte limit", [](auto& a) { a.line.assign(kWpdAgentMaxTextBytes + 1U, 'a'); }},
        {"a requested rectangle without a picture", [](auto& a) { a = JoinedAnswerWithoutPicture(); a.requested = WpdAgentV3AfRect{0U, 0U, 1U, 1U}; }},
        {"a requested rectangle of zero width", [](auto& a) { a.requested = WpdAgentV3AfRect{1U, 1U, 0U, 5U}; }},
        {"a requested rectangle past the right edge", [](auto& a) { a.requested = WpdAgentV3AfRect{900U, 1U, 61U, 5U}; }},
        {"a requested rectangle past the bottom edge", [](auto& a) { a.requested = WpdAgentV3AfRect{1U, 396U, 5U, 5U}; }},
        {"a requested rectangle that starts outside", [](auto& a) { a.requested = WpdAgentV3AfRect{960U, 1U, 1U, 1U}; }},
        {"an alias of the wrong shape", [](auto& a) { a.cameras[0].alias = "cam-a"; }},
        {"a reported rectangle without a picture", [](auto& a) { a = JoinedAnswerWithoutPicture(); a.cameras[0].reported = WpdAgentV3AfRect{0U, 0U, 1U, 1U}; }},
        {"a reported rectangle of zero height", [](auto& a) { a.cameras[0].reported = WpdAgentV3AfRect{1U, 1U, 5U, 0U}; }},
        {"a reported rectangle past the right edge", [](auto& a) { a.cameras[0].reported = WpdAgentV3AfRect{950U, 1U, 11U, 5U}; }},
        {"a focus mark without a reported rectangle", [](auto& a) { a.cameras[0].reported.reset(); }},
        {"a camera line with a run id", [](auto& a) { a.cameras[0].line = "From run-12-3"; }},
        {"a camera reason with a camera alias", [](auto& a) { a.cameras[1].reason = "Placeholder CAM-B reason"; }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = JoinedAnswer();
        change(answer);
        Check(CheckWpdAgentV3AfAreaJoined(answer) != nullptr && JoinedWriterRefuses(answer), "the writer refuses", name);
    }
    // The largest numbers and a rectangle that ends exactly on the edge are inside.
    auto edge = JoinedAnswer();
    edge.frame_number = kWpdAgentV3MaxCounter;
    edge.placement_serial = kWpdAgentV3MaxJoinedSerial;
    edge.frame_width = kWpdAgentV3MaxJoinedFrameDimension;
    edge.frame_height = kWpdAgentV3MaxJoinedFrameDimension;
    edge.requested = WpdAgentV3AfRect{928U, 960U, 96U, 64U};
    edge.cameras[0].reported = WpdAgentV3AfRect{0U, 0U, 1024U, 1024U};
    const auto edge_bytes = BuildWpdAgentV3AfAreaJoinedResponse(id, edge);
    const auto edge_read = ParseWpdAgentV3Response(edge_bytes, expectation);
    Check(CheckWpdAgentV3AfAreaJoined(edge) == nullptr && edge_read.ok &&
        edge_bytes.find("\"placementSerial\":9007199254740991") != std::string::npos, "the largest numbers and a rectangle on the last pixel are inside");

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", AfBreak(bytes, "\"frameNumber\"", "\"extra\":1,\"frameNumber\"")},
        {"an unknown field of a camera", AfBreak(bytes, "\"alias\":\"CAM-A\"", "\"extra\":1,\"alias\":\"CAM-A\"")},
        {"an unknown field of the click", AfBreak(bytes, "\"allowed\":true", "\"extra\":1,\"allowed\":true")},
        {"a missing field of a camera", AfBreak(bytes, "\"focusMark\":true,", "")},
        {"a frame number as a string", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":\"21\"")},
        {"a negative frame number", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":-1")},
        {"a serial of 2^53", AfBreak(bytes, "\"placementSerial\":5", "\"placementSerial\":9007199254740992")},
        {"a negative serial", AfBreak(bytes, "\"placementSerial\":5", "\"placementSerial\":-1")},
        {"a serial that is not whole", AfBreak(bytes, "\"placementSerial\":5", "\"placementSerial\":5.5")},
        {"a serial as a string", AfBreak(bytes, "\"placementSerial\":5", "\"placementSerial\":\"5\"")},
        {"a fractional width", AfBreak(bytes, "\"frameWidth\":960", "\"frameWidth\":960.5")},
        {"a width past the limit", AfBreak(bytes, "\"frameWidth\":960", "\"frameWidth\":1025")},
        {"a click flag that is not a boolean", AfBreak(bytes, "\"allowed\":true", "\"allowed\":1")},
        {"a click allowed with a reason", AfBreak(bytes, "\"reason\":\"\"", "\"reason\":\"Placeholder reason\"")},
        {"a requested rectangle with a missing edge", AfBreak(bytes, "\"x\":480,", "")},
        {"a requested rectangle that is not an object", AfBreak(bytes, "\"requested\":{\"x\":480,\"y\":180,\"width\":96,\"height\":64}", "\"requested\":0")},
        {"a requested rectangle past the picture", AfBreak(bytes, "\"x\":480", "\"x\":950")},
        {"a reported rectangle with a negative edge", AfBreak(bytes, "\"x\":300", "\"x\":-300")},
        {"a focus mark that is a string", AfBreak(bytes, "\"focusMark\":true", "\"focusMark\":\"true\"")},
        {"a focus mark that is a number", AfBreak(bytes, "\"focusMark\":false", "\"focusMark\":0")},
        {"a line that is not a string", AfBreak(bytes, "\"line\":\"\",\"requested\"", "\"line\":5,\"requested\"")},
        {"a camera reason that is not a string", AfBreak(bytes, "\"reason\":\"\"}]", "\"reason\":null}]")},
        {"a camera reason with a camera alias", AfBreak(bytes, "\"reason\":\"\"}]", "\"reason\":\"Placeholder CAM-B reason\"}]")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }
    // A mark with no reported rectangle, written by hand.
    Check(!ParseWpdAgentV3Response(AfBreak(bytes, "\"reported\":{\"x\":300,\"y\":150,\"width\":96,\"height\":64}", "\"reported\":null"), expectation).ok,
        "the reader refuses a focus mark without a reported rectangle");

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. The operation has no press
    // and no camera, so a refusal of another operation is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }
    // The refusals of the press: the codes of a press with no camera, so UnknownCameraAlias is not among them.
    for (const auto press : {Press::MoveAfAreaJoined}) {
        const auto press_expectation = Expectation::ForPressRefusal("wd-8311", press);
        for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
                 Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
                 Rejection::UnsupportedOperation, Rejection::AgentFailure, Rejection::UnknownPress, Rejection::InvalidPressId,
                 Rejection::PressAlreadySeen, Rejection::PressIdTableFull}) {
            Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8311"), press_expectation).ok,
                "a refusal of the press is read", WpdAgentV3RejectionCode(code));
        }
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnknownCameraAlias, "wd-8311"), press_expectation).ok,
            "the press names no camera, so a refusal for a camera is refused");
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::LiveViewFrameUnavailable, "wd-8311"), press_expectation).ok,
            "a refusal of a frame is refused");
    }
}

// The samples of the section `afAreaJoined` of the index (#442): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckAfAreaJoinedSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("afAreaJoined").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::AfAreaJoined) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::AfAreaJoined) &&
        section.at("press").string == WpdAgentV3PressName(Press::MoveAfAreaJoined) && !section.contains("focusPress"),
        "afAreaJoined index names");
    std::vector<std::string_view> own_codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::MoveAfAreaJoined)) own_codes.push_back(WpdAgentV3PressCodeName(code));
    Check(std::ranges::equal(Strings(section.at("pressNotAllowedCodes")), own_codes), "afAreaJoined index codes");
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "afAreaJoined index limit", key);
    };
    limit("maxCameras", kWpdAgentMaxCameras);
    limit("maxFrameDimension", kWpdAgentV3MaxJoinedFrameDimension);
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxSerial", kWpdAgentV3MaxJoinedSerial);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the part.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the joined AF area is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("af-area", 0) != 0U, "the afAreaJoined samples are not among the cases", item.object.at("id").string);
    }
    for (const auto press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string && press != "FocusAfterJoinedMove", "the press table of hello does not hold the joined presses", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("AfAreaJoined") == std::string::npos && hello.find("afAreaJoined") == std::string::npos &&
        hello.find("FocusAfterJoinedMove") == std::string::npos, "hello does not name the joined AF area");

    // Every afAreaJoined file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("af-area-joined")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the afAreaJoined files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> codes;
    std::set<std::string> refused_results;
    std::set<std::string> marks;
    std::size_t states = 0, read_refusals = 0, press_accepts = 0, press_refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "afAreaJoined sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            Check(!fields.contains("focusOffered"), id, "the sample has no field of the removed second press");
            const WpdAgentV3OptionalParts parts{.af_area_joined = offered};
            const bool is_press = fields.at("operation").string == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);
            const std::string result_code = fields.at("resultCode").string;

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto name = is_press ? Parse(request).object.at("payload").object.at("press").string : std::string();
                const auto stand_in = WpdAgentV3PressPayload{.press = is_press ? WpdAgentV3PressFromName(name).value_or(Press::MoveAfAreaJoined) : Press::MoveAfAreaJoined,
                    .press_id = PressId(1)};
                const auto expectation = is_press ? Expectation::ForPress(parsed.request_id, stand_in)
                                                  : Expectation::ForAfAreaJoined(parsed.request_id, aliases);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                (is_press ? press_refusals : read_refusals) += 1;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind != "refuse" || result_code == "PressNotAllowed" || result_code == "PressAlreadySeen", id,
                "a refused request that is read is refused by the session or the ledger");
            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);

            if (!is_press) {
                Check(kind == "accept" && received.ok, id, received.violation);
                if (!received.ok) continue;
                ++states;
                Check(received.response.success && received.response.result_code == result_code, id, "response code");
                Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                const auto* joined = std::get_if<WpdAgentV3AfAreaJoinedAnswer>(&received.response.payload);
                Check(joined != nullptr && CheckWpdAgentV3AfAreaJoined(*joined) == nullptr, id, "the answer passes the check");
                if (joined != nullptr) {
                    for (const auto& camera : joined->cameras) {
                        marks.insert(camera.focus_mark.has_value() ? (*camera.focus_mark ? "true" : "false") : "null");
                    }
                }
                Check(!ParseWpdAgentV3Response(answer, Expectation::ForAfArea(parsed.request.request_id, aliases)).ok &&
                    !ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id,
                    "the answer is not the answer of another operation");
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::MoveAfAreaJoined, id, "the press is a joined press");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (const auto after = fields.find("after"); after != fields.end()) {
                for (const auto& predecessor : Strings(after->second)) {
                    const auto before = std::ranges::find_if(section.at("cases").array, [&](const JsonValue& row) {
                        return row.object.at("id").string == predecessor;
                    });
                    if (before == section.at("cases").array.end()) throw std::logic_error("unknown fixture predecessor");
                    const auto prior = ParseWpdAgentV3Request(ReadFile(fixtures / before->object.at("request").string), aliases,
                        false, false, false, kJoinedParts);
                    if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                    bool prior_refused = true;
                    Check(JudgeRecalibration(prior.request, ledger, aliases, std::nullopt, prior_refused) ==
                        Compact(ReadFile(fixtures / before->object.at("response").string)) && !prior_refused, id, "predecessor judgment");
                }
            }
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(received.response.success && result_code == "PressAccepted" && repeated != nullptr &&
                    repeated->press == parsed.request.press && repeated->press_id == parsed.request.press_id, id, "the acceptance repeats the press");
                if (repeated != nullptr && parsed.request.press == Press::MoveAfAreaJoined) {
                    Check(repeated->af_seen_frame == parsed.request.af_seen_frame && repeated->af_joined_seen_serial == parsed.request.af_joined_seen_serial &&
                        repeated->af_frame_width == parsed.request.af_frame_width && repeated->af_frame_height == parsed.request.af_frame_height &&
                        repeated->af_x == parsed.request.af_x && repeated->af_y == parsed.request.af_y && repeated->camera_alias.empty(), id,
                        "the acceptance repeats the picture and the pixel");
                }
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            const auto code = fields.find("code");
            const std::optional<Code> session_refusal = code == fields.end() ? std::nullopt : WpdAgentV3PressCodeFromName(code->second.string);
            Check(code == fields.end() || session_refusal.has_value(), id, "the code of the sample is a code");
            Check(JudgeRecalibration(parsed.request, ledger, aliases, session_refusal, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code, id, "the refusal is read");
            if (code != fields.end()) {
                Check(result_code == "PressNotAllowed", id, "only PressNotAllowed has a code");
                const auto* payload = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
                Check(payload != nullptr && payload->code == session_refusal, id, "the code is read");
                codes.insert(code->second.string);
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 4U && read_refusals == 2U && press_accepts == 2U && press_refusals == 13U, "afAreaJoined sample counts",
        std::to_string(states) + "/" + std::to_string(read_refusals) + "/" + std::to_string(press_accepts) + "/" +
        std::to_string(press_refusals));
    Check(codes.size() == own_codes.size(), "every code of the presses has a refusal");
    Check(marks == std::set<std::string>{"true", "false", "null"}, "the focus mark is true, false and null in some sample");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen",
             "PressNotAllowed", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

// ---------------------------------------------------------------------------
// The marks of the AF frames (optional, #442): the operation `afAreaMarks` and its answer
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kMarksParts{.af_area_marks = true};

WpdAgentV3AfAreaMarks MarksAnswer() {
    WpdAgentV3AfAreaMarks marks;
    marks.cameras = {WpdAgentV3AfAreaMarksCamera{"CAM-A", 21U, true}, WpdAgentV3AfAreaMarksCamera{"CAM-B", 34U, false}};
    return marks;
}

bool MarksWriterRefuses(const WpdAgentV3AfAreaMarks& marks) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3AfAreaMarksResponse("wd-8401", marks)); });
}

void CheckAfAreaMarksOperation(const std::vector<std::string>& aliases) {
    // The names. The operation is outside the fixed tables: no press, and the eleven presses and the seventeen codes stay.
    Check(WpdAgentV3OperationName(Operation::AfAreaMarks) == "afAreaMarks" && WpdAgentV3OperationFromName("afAreaMarks") == Operation::AfAreaMarks &&
        WpdAgentV3SuccessCode(Operation::AfAreaMarks) == "AfAreaMarks" && kWpdAgentV3ResultAfAreaMarks == "AfAreaMarks" &&
        !WpdAgentV3OperationFromName("AfAreaMarks") && !WpdAgentV3OperationFromName("afareamarks"), "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[12] == "afAreaMarks" &&
        static_cast<std::size_t>(Operation::AfAreaMarks) == static_cast<std::size_t>(Operation::AfAreaJoined) + 1U,
        "the new operation follows afAreaJoined and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the marks are outside the fixed tables");
    for (const auto operation : {Operation::Hello, Operation::AfArea, Operation::AfAreaJoined}) {
        Check(WpdAgentV3SuccessCode(operation) != WpdAgentV3SuccessCode(Operation::AfAreaMarks), "the answer has a name of its own");
    }

    // The operation takes no field and is opened by its own part only.
    const std::string id = "wd-8401";
    const auto request = RecalOperationRequest("afAreaMarks", "{}", id);
    const auto read = ParseWpdAgentV3Request(request, aliases, false, false, false, kMarksParts);
    Check(read.ok && read.request.operation == Operation::AfAreaMarks && read.request.request_id == id &&
        BuildWpdAgentV3Request(read.request) == request, "the operation is read and round trips to the same bytes");
    const auto none = ParseWpdAgentV3Request(request, aliases);
    Check(!none.ok && none.rejection == Rejection::UnsupportedOperation && none.request_id == id,
        "an Agent without the marks does not know the operation");
    Check(!ParseWpdAgentV3Request(request, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true}}) {
        const auto wrong = ParseWpdAgentV3Request(request, aliases, true, true, true, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    // The marks part opens nothing else: not the operations of the other AF parts, and none of their presses.
    for (const std::string_view other : {"afArea", "afAreaJoined", "calibration", "oneCameraCapture"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest(other, "{}", id), aliases, false, false, false, kMarksParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "the marks part does not open another operation", other);
    }
    const std::string press_id = PressId(91);
    for (const auto& [name, fields] : {std::pair<std::string_view, std::string>{"MoveAfArea", AfFields()},
             std::pair<std::string_view, std::string>{"MoveAfAreaJoined", JoinedFields()},
             std::pair<std::string_view, std::string>{"FocusAfterJoinedMove", std::string()}}) {
        const auto wrong = ParseWpdAgentV3Request(RecalPressRequest(name, press_id, fields), aliases, false, false, false, kMarksParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "the marks part opens no press", name);
    }
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("afAreaMarks", "{\"cameraAlias\":\"CAM-A\"}", id), aliases, false, false, false, kMarksParts);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a camera selector is refused");

    // The writer of the request refuses a request id of the wrong shape: a request id is 1 to 128 characters of letters, digits, '.', '-'
    // and '_' (IsWpdAgentRequestId, the rule of the operations before), so a space is outside it ("bad" would be a valid id).
    WpdAgentV3Request built;
    built.request_id = "bad id";
    built.operation = Operation::AfAreaMarks;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a request id of the wrong shape is not written");
}

void CheckAfAreaMarksAnswer(const std::vector<std::string>& aliases) {
    const std::string id = "wd-8401";
    const auto expectation = Expectation::ForAfAreaMarks(id, aliases);

    // A valid answer is written, read and written back to the same bytes.
    const auto good = MarksAnswer();
    Check(CheckWpdAgentV3AfAreaMarks(good) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3AfAreaMarksResponse(id, good);
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "AfAreaMarks", "an afAreaMarks answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3AfAreaMarks>(&read.response.payload);
        Check(payload != nullptr && payload->cameras == good.cameras && payload->cameras[0].focus_mark == std::optional<bool>(true) &&
            payload->cameras[1].focus_mark == std::optional<bool>(false), "the answer is read as it was written");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "an afAreaMarks answer round trips to the same bytes");
    }
    Check(bytes.find("\"payload\":{\"cameras\":[{\"alias\":\"CAM-A\",\"frameNumber\":21,\"focusMark\":true},"
                     "{\"alias\":\"CAM-B\",\"frameNumber\":34,\"focusMark\":false}]}") != std::string::npos,
        "the answer carries the alias, the frame number and the mark, and nothing else");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfArea(id, aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaJoined(id, aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForSeamView(id)).ok, "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaMarks("wd-8402", aliases)).ok, "an answer for another request id is refused");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaMarks(id, {})).ok, "the expectation must hold the registered cameras");

    // The three values of the mark; a camera without a header has no frame number.
    WpdAgentV3AfAreaMarks mixed;
    mixed.cameras = {WpdAgentV3AfAreaMarksCamera{"CAM-A", 21U, true}, WpdAgentV3AfAreaMarksCamera{"CAM-B", 0U, std::nullopt}};
    const auto mixed_bytes = BuildWpdAgentV3AfAreaMarksResponse(id, mixed);
    Check(!MarksWriterRefuses(mixed) && ParseWpdAgentV3Response(mixed_bytes, expectation).ok &&
        mixed_bytes.find("\"frameNumber\":0,\"focusMark\":null") != std::string::npos, "a camera without a usable header is an answer");
    WpdAgentV3AfAreaMarks nothing;
    nothing.cameras = {WpdAgentV3AfAreaMarksCamera{"CAM-A", 0U, std::nullopt}, WpdAgentV3AfAreaMarksCamera{"CAM-B", 0U, std::nullopt}};
    Check(!MarksWriterRefuses(nothing) && ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaMarksResponse(id, nothing), expectation).ok,
        "an answer in which no camera has a header is an answer");
    // A frame number without a mark is refused like a mark without a frame, as the client refuses it: the writer cannot send it.
    WpdAgentV3AfAreaMarks no_mark;
    no_mark.cameras = {WpdAgentV3AfAreaMarksCamera{"CAM-A", 5U, std::nullopt}, WpdAgentV3AfAreaMarksCamera{"CAM-B", 6U, true}};
    Check(CheckWpdAgentV3AfAreaMarks(no_mark) != nullptr && MarksWriterRefuses(no_mark), "a frame number with no mark is refused");

    // The cameras: the cameras of hello, once each, in its order.
    auto reversed = MarksAnswer();
    std::swap(reversed.cameras[0], reversed.cameras[1]);
    Check(!MarksWriterRefuses(reversed) && !ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaMarksResponse(id, reversed), expectation).ok,
        "cameras in another order than hello are a violation");
    auto fewer = MarksAnswer();
    fewer.cameras.pop_back();
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaMarksResponse(id, fewer), expectation).ok, "a missing camera is a violation");
    auto stranger = MarksAnswer();
    stranger.cameras[1].alias = "CAM-Z";
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3AfAreaMarksResponse(id, stranger), expectation).ok, "a camera that is not registered is a violation");
    auto twice = MarksAnswer();
    twice.cameras[1].alias = "CAM-A";
    Check(MarksWriterRefuses(twice), "a camera given twice is not written");
    WpdAgentV3AfAreaMarks empty;
    Check(MarksWriterRefuses(empty), "an answer without a camera is not written");
    auto many = MarksAnswer();
    many.cameras.assign(kWpdAgentMaxCameras + 1U, WpdAgentV3AfAreaMarksCamera{"CAM-A", 1U, true});
    Check(MarksWriterRefuses(many), "more cameras than the limit are not written");

    // The rules that the answer decides alone are refused by the writer.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3AfAreaMarks&)>>> breaks{
        {"a frame number past the limit", [](auto& a) { a.cameras[0].frame_number = kWpdAgentV3MaxCounter + 1U; }},
        {"a mark without a frame", [](auto& a) { a.cameras[0].frame_number = 0U; }},
        {"an alias of the wrong shape", [](auto& a) { a.cameras[0].alias = "cam-a"; }},
        {"an empty alias", [](auto& a) { a.cameras[0].alias.clear(); }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = MarksAnswer();
        change(answer);
        Check(CheckWpdAgentV3AfAreaMarks(answer) != nullptr && MarksWriterRefuses(answer), "the writer refuses", name);
    }
    // The largest frame number is inside.
    auto edge = MarksAnswer();
    edge.cameras[0].frame_number = kWpdAgentV3MaxCounter;
    const auto edge_bytes = BuildWpdAgentV3AfAreaMarksResponse(id, edge);
    Check(CheckWpdAgentV3AfAreaMarks(edge) == nullptr && ParseWpdAgentV3Response(edge_bytes, expectation).ok &&
        edge_bytes.find("\"frameNumber\":2147483647") != std::string::npos, "the largest frame number is inside");

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", AfBreak(bytes, "\"cameras\"", "\"extra\":1,\"cameras\"")},
        {"an unknown field of a camera", AfBreak(bytes, "\"alias\":\"CAM-A\"", "\"extra\":1,\"alias\":\"CAM-A\"")},
        {"a missing field of a camera", AfBreak(bytes, "\"frameNumber\":21,", "")},
        {"a missing mark", AfBreak(bytes, ",\"focusMark\":true", "")},
        {"a position in a camera", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":21,\"x\":10")},
        {"a frame number as a string", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":\"21\"")},
        {"a negative frame number", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":-1")},
        {"a fractional frame number", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":21.5")},
        {"a frame number past the limit", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":2147483648")},
        {"a mark that is a string", AfBreak(bytes, "\"focusMark\":true", "\"focusMark\":\"true\"")},
        {"a mark that is a number", AfBreak(bytes, "\"focusMark\":false", "\"focusMark\":0")},
        {"a mark without a frame", AfBreak(bytes, "\"frameNumber\":21", "\"frameNumber\":0")},
        {"cameras that are not a list", AfBreak(bytes, "\"cameras\":[", "\"cameras\":{\"a\":[")},
        {"an alias that is not a string", AfBreak(bytes, "\"alias\":\"CAM-A\"", "\"alias\":1")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. The operation has no press
    // and no camera, so a refusal of a press, of a camera or of another operation is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }
    // PressNotAllowed is a refusal of a press and is written only with the code of that press (BuildWpdAgentV3PressNotAllowed). Asked for
    // through BuildWpdAgentV3Rejection without a code it is written as AgentFailure, which the operation does carry, so the refusal of a
    // press is built with its code here.
    for (const auto code : WpdAgentV3PressCodesOf(Press::MoveAfAreaJoined)) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3PressNotAllowed(id, Press::MoveAfAreaJoined, code), expectation).ok,
            "a refusal of another operation is refused", "PressNotAllowed");
    }
}

// The samples of the section `afAreaMarks` of the index (#442): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckAfAreaMarksSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("afAreaMarks").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::AfAreaMarks) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::AfAreaMarks), "afAreaMarks index names");
    const auto& limits = section.at("limits").object;
    Check(limits.at("maxCameras").string == std::to_string(kWpdAgentMaxCameras), "afAreaMarks index limit maxCameras");
    Check(limits.at("maxCounter").string == std::to_string(kWpdAgentV3MaxCounter), "afAreaMarks index limit maxCounter");

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the operation.
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("af-area", 0) != 0U, "the afAreaMarks samples are not among the cases", item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("AfAreaMarks") == std::string::npos && hello.find("afAreaMarks") == std::string::npos, "hello does not name the AF area marks");

    // Every afAreaMarks file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("af-area-marks")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the afAreaMarks files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> marks;
    std::set<std::string> refused_results;
    std::size_t states = 0, refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "afAreaMarks sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const WpdAgentV3OptionalParts parts{.af_area_marks = fields.at("offered").boolean};
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            const std::string result_code = fields.at("resultCode").string;
            Check(fields.at("operation").string == "afAreaMarks", id, "the sample is of the operation");
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForAfAreaMarks(parsed.request_id, aliases));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                ++refusals;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind == "accept", id, "a refused request is refused by its form");
            Check(parsed.request.operation == Operation::AfAreaMarks, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            ++states;
            Check(received.response.success && received.response.result_code == result_code, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            const auto* payload = std::get_if<WpdAgentV3AfAreaMarks>(&received.response.payload);
            Check(payload != nullptr && CheckWpdAgentV3AfAreaMarks(*payload) == nullptr, id, "the answer passes the check");
            if (payload != nullptr) {
                for (const auto& camera : payload->cameras) {
                    marks.insert(camera.focus_mark.has_value() ? (*camera.focus_mark ? "true" : "false") : "null");
                    Check(camera.focus_mark.has_value() == (camera.frame_number != 0U), id, "a frame number is there exactly when a mark is");
                }
            }
            Check(!ParseWpdAgentV3Response(answer, Expectation::ForAfArea(parsed.request.request_id, aliases)).ok &&
                !ParseWpdAgentV3Response(answer, Expectation::ForAfAreaJoined(parsed.request.request_id, aliases)).ok, id,
                "the answer is not the answer of another operation");
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 3U && refusals == 2U, "afAreaMarks sample counts", std::to_string(states) + "/" + std::to_string(refusals));
    Check(marks == std::set<std::string>{"true", "false", "null"}, "the focus mark is true, false and null in some sample");
    for (const char* needed : {"UnexpectedField", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

// ---------------------------------------------------------------------------
// The band of the joined live picture (optional, #454): the operation `compositeOverlap` and its answer
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kOverlapParts{.composite_overlap = true};

// A small answer of made-up numbers: four rows of a 32 x 4 picture whose seam column is 16.
WpdAgentV3CompositeOverlap OverlapAnswer() {
    WpdAgentV3CompositeOverlap overlap;
    overlap.frame_number = 12U;
    overlap.placement_serial = 0U;
    overlap.width = 32U;
    overlap.height = 4U;
    overlap.seam_column = 16U;
    overlap.first = {10U, 11U, 12U, 11U};
    overlap.end = {22U, 23U, 24U, 23U};
    return overlap;
}

bool OverlapWriterRefuses(const WpdAgentV3CompositeOverlap& overlap) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3CompositeOverlapResponse("wd-8801", overlap)); });
}

void CheckCompositeOverlapOperation(const std::vector<std::string>& aliases) {
    // The names. The operation is outside the fixed tables: no press, and the eleven presses and the seventeen codes stay.
    Check(WpdAgentV3OperationName(Operation::CompositeOverlap) == "compositeOverlap" &&
        WpdAgentV3OperationFromName("compositeOverlap") == Operation::CompositeOverlap &&
        WpdAgentV3SuccessCode(Operation::CompositeOverlap) == "CompositeOverlap" && kWpdAgentV3ResultCompositeOverlap == "CompositeOverlap" &&
        !WpdAgentV3OperationFromName("CompositeOverlap") && !WpdAgentV3OperationFromName("compositeoverlap"),
        "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[16] == "compositeOverlap" &&
        kWpdAgentV3OperationNames[17] == "resultOriginals" &&
        static_cast<std::size_t>(Operation::CompositeOverlap) == static_cast<std::size_t>(Operation::ReadSendsEnded) + 1U,
        "the new operation follows readSendsEnded and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the band is outside the fixed tables");
    for (std::size_t index = 0; index < kWpdAgentV3OperationNames.size(); ++index) {
        if (static_cast<Operation>(index) == Operation::CompositeOverlap) continue;
        Check(WpdAgentV3SuccessCode(static_cast<Operation>(index)) != WpdAgentV3SuccessCode(Operation::CompositeOverlap),
            "the answer has a name of its own", kWpdAgentV3OperationNames[index]);
    }

    // The operation takes no field and is opened by its own part only.
    const std::string id = "wd-8801";
    const auto request = RecalOperationRequest("compositeOverlap", "{}", id);
    const auto read = ParseWpdAgentV3Request(request, aliases, false, false, false, kOverlapParts);
    Check(read.ok && read.request.operation == Operation::CompositeOverlap && read.request.request_id == id &&
        BuildWpdAgentV3Request(read.request) == request, "the operation is read and round trips to the same bytes");
    const auto none = ParseWpdAgentV3Request(request, aliases);
    Check(!none.ok && none.rejection == Rejection::UnsupportedOperation && none.request_id == id,
        "an Agent without the band does not know the operation");
    Check(!ParseWpdAgentV3Request(request, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true},
             WpdAgentV3OptionalParts{.af_area_marks = true}, WpdAgentV3OptionalParts{.result_preview = true},
             WpdAgentV3OptionalParts{.sends_ended = true}}) {
        const auto wrong = ParseWpdAgentV3Request(request, aliases, true, true, true, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    // The band part opens nothing else.
    for (const std::string_view other : {"afArea", "afAreaJoined", "afAreaMarks", "calibration", "oneCameraCapture", "resultPreview",
             "readSendsEnded"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest(other, "{}", id), aliases, false, false, false, kOverlapParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "the band part does not open another operation", other);
    }
    // No field is accepted, whatever it is called.
    for (const std::string_view payload : {"{\"frameNumber\":12}", "{\"cameraAlias\":\"CAM-A\"}", "{\"x\":1}"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest("compositeOverlap", payload, id), aliases, false, false, false, kOverlapParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnexpectedField, "a payload that is not {} is refused", payload);
    }
    const auto extra = ParseWpdAgentV3Request(RecalOperationRequest("compositeOverlap", "{\"frameNumber\":12}", id), aliases, false, false, false,
        kOverlapParts);
    Check(!extra.ok && extra.rejection == Rejection::UnexpectedField && extra.request_id == id, "a field is an UnexpectedField");

    // The writer of the request refuses a request id of the wrong shape.
    WpdAgentV3Request built;
    built.request_id = "bad id";
    built.operation = Operation::CompositeOverlap;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a request id of the wrong shape is not written");
}

void CheckCompositeOverlapAnswer(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const std::string id = "wd-8801";
    const auto expectation = Expectation::ForCompositeOverlap(id);

    // A valid answer is written, read and written back to the same bytes, and it has the seven items and no more.
    const auto good = OverlapAnswer();
    Check(CheckWpdAgentV3CompositeOverlap(good) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3CompositeOverlapResponse(id, good);
    Check(bytes.find("\"payload\":{\"frameNumber\":12,\"placementSerial\":0,\"width\":32,\"height\":4,\"seamColumn\":16,"
                     "\"first\":[10,11,12,11],\"end\":[22,23,24,23]}}") != std::string::npos,
        "the answer carries the picture, the seam column and the two lists, and nothing else");
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "CompositeOverlap", "a compositeOverlap answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3CompositeOverlap>(&read.response.payload);
        Check(payload != nullptr && *payload == good, "the answer is read as it was written");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "a compositeOverlap answer round trips to the same bytes");
    }
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForCompositeFrame(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaMarks(id, aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForSendsEnded(id)).ok, "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForCompositeOverlap("wd-8802")).ok, "an answer for another request id is refused");

    // The answer of compositeFrame is not the answer of this operation, and its bytes are what they were.
    const auto frame_bytes = ReadFile(fixtures / "composite-frame.response.json");
    const auto frame = ParseWpdAgentV3Response(frame_bytes, Expectation::ForCompositeFrame("wd-0007"));
    Check(frame.ok && frame.response.success && std::holds_alternative<WpdAgentV2CompositeFramePayload>(frame.response.payload),
        "the compositeFrame sample is still read as before", frame.violation);
    Check(!ParseWpdAgentV3Response(frame_bytes, Expectation::ForCompositeOverlap("wd-0007")).ok, "an answer of compositeFrame is not this answer");

    // The edges of the range: the smallest and the largest picture are inside, one more is not.
    WpdAgentV3CompositeOverlap smallest;
    smallest.frame_number = 1U;
    smallest.width = 1U;
    smallest.height = 1U;
    smallest.seam_column = 0U;
    smallest.first = {0U};
    smallest.end = {1U};
    Check(!OverlapWriterRefuses(smallest) && ParseWpdAgentV3Response(BuildWpdAgentV3CompositeOverlapResponse(id, smallest), expectation).ok,
        "the smallest picture is an answer");
    WpdAgentV3CompositeOverlap largest;
    largest.frame_number = kWpdAgentV3MaxCounter;
    largest.placement_serial = kWpdAgentV3MaxCounter;
    largest.width = kWpdAgentV2MaxCompositeFrameDimension;
    largest.height = kWpdAgentV2MaxCompositeFrameDimension;
    largest.seam_column = kWpdAgentV2MaxCompositeFrameDimension - 1U;
    largest.first.assign(largest.height, 0U);
    largest.end.assign(largest.height, largest.width);
    const auto largest_bytes = BuildWpdAgentV3CompositeOverlapResponse(id, largest);
    const auto largest_read = ParseWpdAgentV3Response(largest_bytes, expectation);
    Check(largest_bytes.size() <= kWpdAgentMaxResponseBytes && largest_read.ok, "the largest picture is an answer", largest_read.violation);
    if (largest_read.ok) {
        Check(Rewrite(largest_read.response, expectation, aliases) == largest_bytes, "the largest answer round trips to the same bytes");
    }

    // The rules that the answer decides alone are refused by the writer, one by one.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3CompositeOverlap&)>>> breaks{
        {"a frame number of 0", [](auto& a) { a.frame_number = 0U; }},
        {"a frame number past the limit", [](auto& a) { a.frame_number = kWpdAgentV3MaxCounter + 1U; }},
        {"a placement serial past the limit", [](auto& a) { a.placement_serial = kWpdAgentV3MaxCounter + 1U; }},
        {"a width of 0", [](auto& a) { a.width = 0U; }},
        {"a width past the limit", [](auto& a) { a.width = kWpdAgentV2MaxCompositeFrameDimension + 1U; }},
        {"a height of 0", [](auto& a) { a.height = 0U; a.first.clear(); a.end.clear(); }},
        {"a height past the limit", [](auto& a) {
             a.height = kWpdAgentV2MaxCompositeFrameDimension + 1U;
             a.first.assign(a.height, 10U);
             a.end.assign(a.height, 22U);
         }},
        {"a seam column that is not a column", [](auto& a) { a.seam_column = a.width; }},
        {"a first list that is a row short", [](auto& a) { a.first.pop_back(); }},
        {"an end list that is a row long", [](auto& a) { a.end.push_back(22U); }},
        {"a row that starts past the seam", [](auto& a) { a.first[2] = a.seam_column + 1U; }},
        {"a row that ends at the seam", [](auto& a) { a.end[1] = a.seam_column; }},
        {"a row that ends before the seam", [](auto& a) { a.end[1] = a.first[1]; }},
        {"a row that ends past the picture", [](auto& a) { a.end[3] = a.width + 1U; }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = OverlapAnswer();
        change(answer);
        Check(CheckWpdAgentV3CompositeOverlap(answer) != nullptr && OverlapWriterRefuses(answer), "the writer refuses", name);
    }
    // A row that starts at the seam and one that ends one past it are inside.
    auto tight = OverlapAnswer();
    tight.first[0] = tight.seam_column;
    tight.end[0] = tight.seam_column + 1U;
    Check(CheckWpdAgentV3CompositeOverlap(tight) == nullptr && !OverlapWriterRefuses(tight), "a row of one column at the seam is inside");
    // A request id of the wrong shape is not written.
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3CompositeOverlapResponse("bad id", OverlapAnswer())); }),
        "a request id of the wrong shape is not written in the answer");
    // The sentences of the check name no value.
    for (const auto& [name, change] : breaks) {
        auto answer = OverlapAnswer();
        change(answer);
        const std::string_view sentence = CheckWpdAgentV3CompositeOverlap(answer);
        Check(std::ranges::none_of(sentence, [](char c) { return c >= '0' && c <= '9'; }), "a sentence of the check holds no digit", name);
    }

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", AfBreak(bytes, "\"first\"", "\"extra\":1,\"first\"")},
        {"a field of the band that is not documented", AfBreak(bytes, ",\"seamColumn\":16", ",\"seamColumn\":16,\"bandWidth\":10")},
        {"a missing end", AfBreak(bytes, ",\"end\":[22,23,24,23]", "")},
        {"a missing first", AfBreak(bytes, "\"first\":[10,11,12,11],", "")},
        {"a missing seam column", AfBreak(bytes, ",\"seamColumn\":16", "")},
        {"a first list that is a row short", AfBreak(bytes, "[10,11,12,11]", "[10,11,12]")},
        {"an end list that is a row long", AfBreak(bytes, "[22,23,24,23]", "[22,23,24,23,23]")},
        {"a row that starts past the seam", AfBreak(bytes, "[10,11,12,11]", "[10,11,17,11]")},
        {"a row that ends at the seam", AfBreak(bytes, "[22,23,24,23]", "[22,16,24,23]")},
        {"a row that ends before the seam", AfBreak(bytes, "[22,23,24,23]", "[22,23,15,23]")},
        {"a row that ends past the picture", AfBreak(bytes, "[22,23,24,23]", "[22,23,33,23]")},
        {"a seam column outside the picture", AfBreak(bytes, "\"seamColumn\":16", "\"seamColumn\":32")},
        {"a frame number of 0", AfBreak(bytes, "\"frameNumber\":12", "\"frameNumber\":0")},
        {"a frame number as a string", AfBreak(bytes, "\"frameNumber\":12", "\"frameNumber\":\"12\"")},
        {"a frame number past the limit", AfBreak(bytes, "\"frameNumber\":12", "\"frameNumber\":2147483648")},
        {"a negative placement serial", AfBreak(bytes, "\"placementSerial\":0", "\"placementSerial\":-1")},
        {"a width of 0", AfBreak(bytes, "\"width\":32", "\"width\":0")},
        {"a width past the limit", AfBreak(bytes, "\"width\":32", "\"width\":1025")},
        {"a fractional height", AfBreak(bytes, "\"height\":4", "\"height\":4.5")},
        {"a height past the limit", AfBreak(bytes, "\"height\":4", "\"height\":1025")},
        {"a first that is not a list", AfBreak(bytes, "[10,11,12,11]", "10")},
        {"an element that is a string", AfBreak(bytes, "[10,11,12,11]", "[10,\"11\",12,11]")},
        {"an element that is null", AfBreak(bytes, "[22,23,24,23]", "[22,null,24,23]")},
        {"a negative element", AfBreak(bytes, "[10,11,12,11]", "[10,-1,12,11]")},
        {"a fractional element", AfBreak(bytes, "[10,11,12,11]", "[10,11.5,12,11]")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation, AgentFailure and the two codes of compositeFrame.
    // A refusal of a press or of a camera is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure, Rejection::CompositeFrameUnavailable,
             Rejection::CompositeFrameTooLarge}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the operation is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }
}

// The samples of the section `compositeOverlap` of the index (#454): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do, and every file of `reader` refused. The samples are not among the cases, so that the counts and the
// fixed tables of v3 stay as they were.
void CheckCompositeOverlapSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("compositeOverlap").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::CompositeOverlap) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::CompositeOverlap), "compositeOverlap index names");
    const auto& limits = section.at("limits").object;
    Check(limits.at("minSide").string == "1" && limits.at("maxSide").string == std::to_string(kWpdAgentV2MaxCompositeFrameDimension),
        "compositeOverlap index limits minSide and maxSide");
    Check(limits.at("minFrameNumber").string == "1" && limits.at("maxFrameNumber").string == std::to_string(kWpdAgentV3MaxCounter) &&
        limits.at("maxPlacementSerial").string == std::to_string(kWpdAgentV3MaxCounter), "compositeOverlap index limits of the counters");
    std::set<std::string> refusal_names;
    for (const auto& item : section.at("refusals").array) refusal_names.insert(item.string);
    Check(refusal_names == std::set<std::string>{"UnsupportedOperation", "UnexpectedField", "CompositeFrameUnavailable", "CompositeFrameTooLarge"},
        "compositeOverlap index refusals");

    // The samples are not among the cases, and hello does not name the operation.
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("composite-overlap", 0) != 0U, "the compositeOverlap samples are not among the cases",
            item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("CompositeOverlap") == std::string::npos && hello.find("compositeOverlap") == std::string::npos,
        "hello does not name the band");

    // Every composite-overlap file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    const auto& reader_cases = section.at("reader").object.at("cases").array;
    for (const auto& item : reader_cases) listed.insert(item.object.at("response").string);
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("composite-overlap")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the compositeOverlap files of the folder are the files of the section", std::to_string(listed.size()) +
        " listed, " + std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> refused_results;
    std::size_t accepts = 0, refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "compositeOverlap sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const WpdAgentV3OptionalParts parts{.composite_overlap = fields.at("offered").boolean};
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            const std::string result_code = fields.at("resultCode").string;
            Check(fields.at("operation").string == "compositeOverlap", id, "the sample is of the operation");
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForCompositeOverlap(parsed.request_id));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                ++refusals;
                refused_results.insert(result_code);
                continue;
            }

            // A request that is read: the answer is the band or a refusal that the Agent answers with when it holds none.
            Check(parsed.request.operation == Operation::CompositeOverlap, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.result_code == result_code, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            if (kind == "accept") {
                ++accepts;
                Check(received.response.success, id, "the answer is a success");
                const auto* payload = std::get_if<WpdAgentV3CompositeOverlap>(&received.response.payload);
                Check(payload != nullptr && CheckWpdAgentV3CompositeOverlap(*payload) == nullptr, id, "the answer passes the check");
                if (payload != nullptr) {
                    Check(payload->first.size() == payload->height && payload->end.size() == payload->height, id, "one entry for each row");
                    // The rows of the sample differ from row to row, as the rows of a tilted pair do.
                    Check(std::set<std::uint32_t>(payload->first.begin(), payload->first.end()).size() > 1U &&
                        std::set<std::uint32_t>(payload->end.begin(), payload->end.end()).size() > 1U, id, "the two edges differ from row to row");
                }
            } else {
                ++refusals;
                refused_results.insert(result_code);
                Check(!received.response.success, id, "the answer is a refusal");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts == 1U && refusals == 4U, "compositeOverlap sample counts", std::to_string(accepts) + "/" + std::to_string(refusals));
    for (const char* needed : {"UnexpectedField", "UnsupportedOperation", "CompositeFrameUnavailable", "CompositeFrameTooLarge"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }

    // The files of `reader`: each is refused by the reader, one rule each.
    Check(reader_cases.size() == 9U, "compositeOverlap reader case count", std::to_string(reader_cases.size()));
    const auto expectation = Expectation::ForCompositeOverlap("wd-8801");
    for (const auto& item : reader_cases) {
        const auto& file = item.object.at("response").string;
        try {
            Check(item.object.at("readerVerdict").string == "violation", file, "the verdict of the sample");
            const auto text = ReadFile(fixtures / file);
            Check(FixtureTextIsClean(Parse(text)), file, "fixture text");
            const auto received = ParseWpdAgentV3Response(text, expectation);
            Check(!received.ok, file, "the reader refuses the answer");
        } catch (const std::exception& error) {
            Check(false, file, error.what());
        }
    }
}

// ---------------------------------------------------------------------------
// The originals of a result without a composite (optional, #458): the operation `resultOriginals` and its answer
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kOriginalsParts{.result_originals = true};

// Made-up digests of 64 hex characters, one for each camera.
std::string OriginalsDigest(bool first) {
    return first ? std::string("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef")
                 : std::string("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
}

WpdAgentV3Image OriginalOf(std::string_view alias, bool first, std::uint32_t bytes) {
    WpdAgentV3Image image;
    image.role = WpdAgentV3ImageRole::Original;
    image.camera_alias = std::string(alias);
    image.sha256 = OriginalsDigest(first);
    image.bytes = bytes;
    return image;
}

// An answer that offers the two originals of a pair, as the sample result-originals-two.response.json has it.
WpdAgentV3ResultOriginals OriginalsAnswer() {
    WpdAgentV3ResultOriginals answer;
    answer.offered = true;
    answer.run_id = "run-111-1";
    answer.originals = {OriginalOf("CAM-A", true, 644U), OriginalOf("CAM-B", false, 652U)};
    answer.label = std::string(result_originals_text::kLabel);
    answer.note = std::string(result_originals_text::kNote);
    return answer;
}

bool OriginalsWriterRefuses(const WpdAgentV3ResultOriginals& answer, const std::vector<std::string>& aliases) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultOriginalsResponse("wd-8901", answer, aliases)); });
}

void CheckResultOriginalsOperation(const std::vector<std::string>& aliases) {
    // The names. The operation is outside the fixed tables: no press, and the eleven presses and the seventeen codes stay.
    Check(WpdAgentV3OperationName(Operation::ResultOriginals) == "resultOriginals" &&
        WpdAgentV3OperationFromName("resultOriginals") == Operation::ResultOriginals &&
        WpdAgentV3SuccessCode(Operation::ResultOriginals) == "ResultOriginals" && kWpdAgentV3ResultResultOriginals == "ResultOriginals" &&
        !WpdAgentV3OperationFromName("ResultOriginals") && !WpdAgentV3OperationFromName("resultoriginals") &&
        !WpdAgentV3OperationFromName("originals"), "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[17] == "resultOriginals" &&
        kWpdAgentV3OperationNames[18] == "rigLayout" && kWpdAgentV3OperationNames.back() == "rigLayout" &&
        static_cast<std::size_t>(Operation::ResultOriginals) == static_cast<std::size_t>(Operation::CompositeOverlap) + 1U,
        "the new operation follows compositeOverlap and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the originals are outside the fixed tables");
    for (std::size_t index = 0; index < kWpdAgentV3OperationNames.size(); ++index) {
        if (static_cast<Operation>(index) == Operation::ResultOriginals) continue;
        Check(WpdAgentV3SuccessCode(static_cast<Operation>(index)) != WpdAgentV3SuccessCode(Operation::ResultOriginals),
            "the answer has a name of its own", kWpdAgentV3OperationNames[index]);
    }

    // The operation takes no field and is opened by its own part only.
    const std::string id = "wd-8901";
    const auto request = RecalOperationRequest("resultOriginals", "{}", id);
    const auto read = ParseWpdAgentV3Request(request, aliases, false, false, false, kOriginalsParts);
    Check(read.ok && read.request.operation == Operation::ResultOriginals && read.request.request_id == id &&
        BuildWpdAgentV3Request(read.request) == request, "the operation is read and round trips to the same bytes");
    const auto none = ParseWpdAgentV3Request(request, aliases);
    Check(!none.ok && none.rejection == Rejection::UnsupportedOperation && none.request_id == id,
        "an Agent without the part does not know the operation");
    Check(!ParseWpdAgentV3Request(request, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true},
             WpdAgentV3OptionalParts{.af_area_marks = true}, WpdAgentV3OptionalParts{.result_adjust = true},
             WpdAgentV3OptionalParts{.result_preview = true}, WpdAgentV3OptionalParts{.result_dismiss = true},
             WpdAgentV3OptionalParts{.sends_ended = true}, WpdAgentV3OptionalParts{.composite_overlap = true}}) {
        const auto wrong = ParseWpdAgentV3Request(request, aliases, true, true, true, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    // The part opens nothing else.
    for (const std::string_view other : {"afArea", "afAreaJoined", "afAreaMarks", "calibration", "oneCameraCapture", "resultAdjust",
             "resultPreview", "readSendsEnded", "compositeOverlap"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest(other, "{}", id), aliases, false, false, false, kOriginalsParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "the part does not open another operation", other);
    }
    // No field is accepted, whatever it is called (a run is not chosen: the result on the screen is the one).
    for (const std::string_view payload : {"{\"runId\":\"run-111-1\"}", "{\"cameraAlias\":\"CAM-A\"}", "{\"x\":1}"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest("resultOriginals", payload, id), aliases, false, false, false, kOriginalsParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnexpectedField && wrong.request_id == id, "a payload that is not {} is refused", payload);
    }

    // The writer of the request refuses a request id of the wrong shape.
    WpdAgentV3Request built;
    built.request_id = "bad id";
    built.operation = Operation::ResultOriginals;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a request id of the wrong shape is not written");
}

// The rules of the answer: the writer, the reader and the check agree on them.
void ResultOriginalsAnswerRules(const std::vector<std::string>& aliases) {
    const std::string id = "wd-8901";
    const auto expectation = Expectation::ForResultOriginals(id, aliases);

    // An answer that offers is written, read and written back to the same bytes, and it has the five items and no more.
    const auto good = OriginalsAnswer();
    Check(CheckWpdAgentV3ResultOriginals(good, aliases) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3ResultOriginalsResponse(id, good, aliases);
    const std::string items = "{\"cameraAlias\":\"CAM-A\",\"sha256\":\"" + OriginalsDigest(true) + "\",\"bytes\":644},{\"cameraAlias\":\"CAM-B\",\"sha256\":\"" +
        OriginalsDigest(false) + "\",\"bytes\":652}";
    const std::string expected_payload = "\"payload\":{\"offered\":true,\"runId\":\"run-111-1\",\"originals\":[" + items +
        "],\"label\":\"元の画像を出力する\",\"note\":\"撮ったままの元の画像を出力します。つないだ画像ではありません\"}}";
    Check(bytes.find(expected_payload) != std::string::npos, "the answer carries the run, the originals and the two sentences, and nothing else");
    Check(bytes.find("\"role\"") == std::string::npos && bytes.find("path") == std::string::npos && bytes.find('\\') == std::string::npos,
        "the answer names no role and no path");
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "ResultOriginals", "a resultOriginals answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3ResultOriginals>(&read.response.payload);
        Check(payload != nullptr && *payload == good, "the answer is read as it was written");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "a resultOriginals answer round trips to the same bytes");
    }
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForCompositeOverlap(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForResultAdjust(id)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForSendsEnded(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForState(id, aliases)).ok,
        "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForResultOriginals("wd-8902", aliases)).ok, "an answer for another request id is refused");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForResultOriginals(id, {"CAM-A"})).ok, "an answer that names a camera that is not listed is refused");

    // One original is an answer, and so is the answer that offers nothing.
    WpdAgentV3ResultOriginals one = good;
    one.originals = {OriginalOf("CAM-B", false, 652U)};
    Check(CheckWpdAgentV3ResultOriginals(one, aliases) == nullptr && ParseWpdAgentV3Response(BuildWpdAgentV3ResultOriginalsResponse(id, one, aliases), expectation).ok,
        "one original is an answer");
    const WpdAgentV3ResultOriginals nothing;
    const auto nothing_bytes = BuildWpdAgentV3ResultOriginalsResponse(id, nothing, aliases);
    Check(nothing_bytes.find("\"payload\":{\"offered\":false,\"runId\":null,\"originals\":[],\"label\":\"\",\"note\":\"\"}}") != std::string::npos,
        "the answer that offers nothing has a null run, an empty list and two empty sentences");
    const auto nothing_read = ParseWpdAgentV3Response(nothing_bytes, expectation);
    Check(nothing_read.ok && Rewrite(nothing_read.response, expectation, aliases) == nothing_bytes, "the answer that offers nothing round trips to the same bytes",
        nothing_read.violation);

    // The edges: the smallest and the largest size are inside, one more is not.
    auto smallest = good;
    smallest.originals[0].bytes = 1U;
    auto largest = good;
    largest.originals[1].bytes = kWpdAgentV3MaxCounter;
    Check(!OriginalsWriterRefuses(smallest, aliases) && !OriginalsWriterRefuses(largest, aliases), "the smallest and the largest size are inside");
    Check(ParseWpdAgentV3Response(BuildWpdAgentV3ResultOriginalsResponse(id, largest, aliases), expectation).ok, "the largest size is read");

    // The rules that the answer decides alone are refused by the writer, one by one.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3ResultOriginals&)>>> breaks{
        {"a run with nothing offered", [](auto& a) { a.offered = false; a.originals.clear(); a.label.clear(); a.note.clear(); }},
        {"an original with nothing offered", [](auto& a) { a.offered = false; a.run_id.reset(); a.label.clear(); a.note.clear(); }},
        {"a name of the button with nothing offered", [](auto& a) { a.offered = false; a.run_id.reset(); a.originals.clear(); a.note.clear(); }},
        {"a sentence with nothing offered", [](auto& a) { a.offered = false; a.run_id.reset(); a.originals.clear(); a.label.clear(); }},
        {"no run when offered", [](auto& a) { a.run_id.reset(); }},
        {"a run of the wrong form", [](auto& a) { a.run_id = "run-1"; }},
        {"a run that is a path", [](auto& a) { a.run_id = "out/run-111-1"; }},
        {"no original when offered", [](auto& a) { a.originals.clear(); }},
        {"three originals", [](auto& a) { a.originals.push_back(OriginalOf("CAM-A", true, 10U)); }},
        {"the composite as an original", [](auto& a) { a.originals[0].role = WpdAgentV3ImageRole::Composite; }},
        {"an original without a camera", [](auto& a) { a.originals[0].camera_alias.reset(); }},
        {"a camera that is not listed", [](auto& a) { a.originals[1].camera_alias = "CAM-Z"; }},
        {"a camera named twice", [](auto& a) { a.originals[1].camera_alias = "CAM-A"; }},
        {"a digest that is a character short", [](auto& a) { a.originals[0].sha256.pop_back(); }},
        {"a digest that is a character long", [](auto& a) { a.originals[0].sha256 += "a"; }},
        {"a digest that is not hex", [](auto& a) { a.originals[0].sha256[3] = 'g'; }},
        {"an empty digest", [](auto& a) { a.originals[0].sha256.clear(); }},
        {"a size of 0", [](auto& a) { a.originals[0].bytes = 0U; }},
        {"a size past the limit", [](auto& a) { a.originals[1].bytes = kWpdAgentV3MaxCounter + 1U; }},
        {"an empty name of the button", [](auto& a) { a.label.clear(); }},
        {"an empty sentence", [](auto& a) { a.note.clear(); }},
        {"a name that names a camera", [](auto& a) { a.label = "CAM-A の画像を出力する"; }},
        {"a sentence that holds a path", [](auto& a) { a.note = "C:\\out\\run-111-1\\a.jpg を出力します"; }},
        {"a sentence that holds a run id", [](auto& a) { a.note = "run-111-1 の元の画像を出力します"; }},
        {"a sentence that is too long", [](auto& a) { a.note = std::string(513, 'a'); }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = OriginalsAnswer();
        change(answer);
        Check(CheckWpdAgentV3ResultOriginals(answer, aliases) != nullptr && OriginalsWriterRefuses(answer, aliases), "the writer refuses", name);
    }
    // A camera that hello does not list is refused by the writer even though the shape is right.
    Check(CheckWpdAgentV3ResultOriginals(good, {"CAM-A"}) != nullptr && OriginalsWriterRefuses(good, {"CAM-A"}),
        "the writer refuses a camera that hello does not list");
    // A request id of the wrong shape is not written.
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultOriginalsResponse("bad id", good, aliases)); }),
        "a request id of the wrong shape is not written in the answer");
    // The sentences of the check name no value.
    for (const auto& [name, change] : breaks) {
        auto answer = OriginalsAnswer();
        change(answer);
        const std::string_view sentence = CheckWpdAgentV3ResultOriginals(answer, aliases);
        Check(std::ranges::none_of(sentence, [](char c) { return c >= '0' && c <= '9'; }), "a sentence of the check holds no digit", name);
    }

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::string label_item = ",\"label\":\"元の画像を出力する\"";
    const std::string note_item = ",\"note\":\"撮ったままの元の画像を出力します。つないだ画像ではありません\"";
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", AfBreak(bytes, "\"offered\":true", "\"extra\":1,\"offered\":true")},
        {"a field that is not documented", AfBreak(bytes, ",\"runId\":\"run-111-1\"", ",\"runId\":\"run-111-1\",\"path\":\"a\"")},
        {"a missing offered", AfBreak(bytes, "\"offered\":true,", "")},
        {"a missing run", AfBreak(bytes, "\"runId\":\"run-111-1\",", "")},
        {"a missing list", AfBreak(bytes, "\"originals\":[", "\"x\":[")},
        {"a missing name", AfBreak(bytes, label_item, "")},
        {"a missing sentence", AfBreak(bytes, note_item, "")},
        {"an offered that is a string", AfBreak(bytes, "\"offered\":true", "\"offered\":\"true\"")},
        {"nothing offered with the originals", AfBreak(bytes, "\"offered\":true", "\"offered\":false")},
        {"a run that is not a string", AfBreak(bytes, "\"runId\":\"run-111-1\"", "\"runId\":111")},
        {"a run of the wrong form", AfBreak(bytes, "run-111-1", "111")},
        {"a run that is a path", AfBreak(bytes, "run-111-1", "out/run-111-1")},
        {"a run that is empty", AfBreak(bytes, "\"runId\":\"run-111-1\"", "\"runId\":\"\"")},
        {"an empty list when offered", AfBreak(bytes, items, "")},
        {"an unknown camera", AfBreak(bytes, "\"CAM-B\"", "\"CAM-C\"")},
        {"a camera named twice", AfBreak(bytes, "\"CAM-B\"", "\"CAM-A\"")},
        {"a camera that is empty", AfBreak(bytes, "\"cameraAlias\":\"CAM-B\"", "\"cameraAlias\":\"\"")},
        {"a camera that is a number", AfBreak(bytes, "\"cameraAlias\":\"CAM-B\"", "\"cameraAlias\":2")},
        {"an original without a camera", AfBreak(bytes, "\"cameraAlias\":\"CAM-B\",", "")},
        {"an original that has a role", AfBreak(bytes, "\"bytes\":644}", "\"bytes\":644,\"role\":\"original\"}")},
        {"an original that has a path", AfBreak(bytes, "\"bytes\":644}", "\"bytes\":644,\"path\":\"a.jpg\"}")},
        {"an original without a size", AfBreak(bytes, ",\"bytes\":644", "")},
        {"an original without a digest", AfBreak(bytes, "\"sha256\":\"" + OriginalsDigest(true) + "\",", "")},
        {"a digest a character short", AfBreak(bytes, OriginalsDigest(true), OriginalsDigest(true).substr(1))},
        {"a digest that is not hex", AfBreak(bytes, OriginalsDigest(true), "g" + OriginalsDigest(true).substr(1))},
        {"a digest that is a number", AfBreak(bytes, "\"sha256\":\"" + OriginalsDigest(true) + "\"", "\"sha256\":1")},
        {"a size of 0", AfBreak(bytes, "\"bytes\":644", "\"bytes\":0")},
        {"a negative size", AfBreak(bytes, "\"bytes\":644", "\"bytes\":-1")},
        {"a size past the limit", AfBreak(bytes, "\"bytes\":644", "\"bytes\":2147483648")},
        {"a fractional size", AfBreak(bytes, "\"bytes\":644", "\"bytes\":644.5")},
        {"a size that is a string", AfBreak(bytes, "\"bytes\":644", "\"bytes\":\"644\"")},
        {"a name that is empty when offered", AfBreak(bytes, "\"label\":\"元の画像を出力する\"", "\"label\":\"\"")},
        {"a sentence that is empty when offered", AfBreak(bytes, "撮ったままの元の画像を出力します。つないだ画像ではありません", "")},
        {"a name that names a camera", AfBreak(bytes, "元の画像を出力する", "CAM-A の画像を出力する")},
        {"a sentence that holds a path", AfBreak(bytes, "撮ったままの元の画像を出力します。", "C:\\\\out\\\\a.jpg を出力します。")},
        {"a sentence that is a number", AfBreak(bytes, "\"note\":\"撮ったままの元の画像を出力します。つないだ画像ではありません\"", "\"note\":1")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }
    // The answer that offers nothing: each item that does not belong is refused.
    const std::vector<std::pair<std::string, std::string>> nothing_by_hand{
        {"a run", AfBreak(nothing_bytes, "\"runId\":null", "\"runId\":\"run-111-1\"")},
        {"a name", AfBreak(nothing_bytes, "\"label\":\"\"", "\"label\":\"x\"")},
        {"a sentence", AfBreak(nothing_bytes, "\"note\":\"\"", "\"note\":\"x\"")},
        {"an original", AfBreak(nothing_bytes, "\"originals\":[]",
             "\"originals\":[{\"cameraAlias\":\"CAM-A\",\"sha256\":\"" + OriginalsDigest(true) + "\",\"bytes\":1}]")},
    };
    for (const auto& [name, text] : nothing_by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses an answer that offers nothing but has", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. A refusal of a press, of a camera or
    // of the composite is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the operation is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable,
             Rejection::CompositeFrameTooLarge}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }

    // The two sentences of the button are the ones the design names, and they pass the rule of the texts that may be shown.
    Check(result_originals_text::kLabel == "元の画像を出力する" &&
        result_originals_text::kNote == "撮ったままの元の画像を出力します。つないだ画像ではありません", "the name and the sentence of the button");
    Check(IsWpdAgentV3DisplayText(result_originals_text::kLabel) && IsWpdAgentV3DisplayText(result_originals_text::kNote),
        "the name and the sentence of the button pass the rule of the texts that may be shown");
    Check(good.label == result_originals_text::kLabel && good.note == result_originals_text::kNote, "the answer carries the two sentences as they are");
}

// What the Agent offers for the result it shows: the originals of a result without a composite, whatever the reason, and nothing else.
void ResultOriginalsOfFollowsTheResult(const std::vector<std::string>& aliases) {
    const auto result_of = [](WpdAgentV3ResultKind kind, std::vector<WpdAgentV3Image> images) {
        WpdAgentV3Result result;
        result.run_id = "run-222-3";
        result.kind = kind;
        result.images = std::move(images);
        return result;
    };
    WpdAgentV3Image composite;
    composite.role = WpdAgentV3ImageRole::Composite;
    composite.sha256 = OriginalsDigest(true);
    composite.bytes = 900U;
    const auto a = OriginalOf("CAM-A", true, 644U);
    const auto b = OriginalOf("CAM-B", false, 652U);

    // A pair that kept both originals: both are offered, in the order of the images, with the run of the result.
    const auto pair = ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {a, b}));
    Check(pair.offered && pair.run_id == "run-222-3" && pair.originals.size() == 2U && pair.originals[0].camera_alias == "CAM-A" &&
        pair.originals[1].camera_alias == "CAM-B" && pair.originals[0].sha256 == a.sha256 && pair.originals[1].bytes == 652U &&
        pair.label == result_originals_text::kLabel && pair.note == result_originals_text::kNote, "the two originals of a result are offered");
    Check(CheckWpdAgentV3ResultOriginals(pair, aliases) == nullptr, "what is offered passes the check");
    Check(pair.originals[0].role == WpdAgentV3ImageRole::Original && pair.originals[1].role == WpdAgentV3ImageRole::Original,
        "every offered image is an original");
    // The order of the images is the order of the answer.
    const auto swapped = ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {b, a}));
    Check(swapped.offered && swapped.originals[0].camera_alias == "CAM-B" && swapped.originals[1].camera_alias == "CAM-A", "the order of the images is kept");

    // One original: a capture of one camera, or a pair of which one original was saved.
    for (const auto& only : {a, b}) {
        const auto one = ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {only}));
        Check(one.offered && one.originals.size() == 1U && one.originals[0].camera_alias == only.camera_alias &&
            CheckWpdAgentV3ResultOriginals(one, aliases) == nullptr, "the one original of a result is offered", *only.camera_alias);
    }
    // The capture of one camera: the camera of the result does not matter.
    auto one_camera = result_of(WpdAgentV3ResultKind::OriginalsOnly, {b});
    one_camera.one_camera = "CAM-B";
    const auto one_camera_answer = ResultOriginalsOf(one_camera);
    Check(one_camera_answer.offered && one_camera_answer.originals.size() == 1U, "the original of a capture of one camera is offered");
    // The side of the cameras, the warnings and the revision do not change what is offered.
    for (const auto side : {WpdAgentV3CameraSide::NotSent, WpdAgentV3CameraSide::Complete, WpdAgentV3CameraSide::Deadline,
             WpdAgentV3CameraSide::Failed, WpdAgentV3CameraSide::Uncertain}) {
        auto result = result_of(WpdAgentV3ResultKind::OriginalsOnly, {a, b});
        result.camera_side = side;
        result.warnings.push_back(WpdAgentV3Warning{});
        result.revision = 7U;
        Check(ResultOriginalsOf(result).offered, "the reason that the result has no composite does not matter");
    }

    // Nothing is offered for a result with a composite, even when its originals are saved.
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::Composite, {composite, a, b})).offered, "a result with a composite offers nothing");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::Composite, {composite})).offered, "a result with only a composite offers nothing");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::Composite, {a, b})).offered, "a result of the kind composite offers nothing whatever its images are");
    // Nothing for a result without a photo, and nothing when no result is shown.
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::None, {})).offered, "a result without a photo offers nothing");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::None, {a})).offered, "a result of the kind none offers nothing whatever its images are");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {})).offered, "a result with no saved original offers nothing");
    Check(!ResultOriginalsOf(std::nullopt).offered, "no result on the screen offers nothing");
    // The answer that offers nothing is the empty answer: no run, no original, no sentence.
    for (const auto& nothing : {ResultOriginalsOf(std::nullopt), ResultOriginalsOf(result_of(WpdAgentV3ResultKind::Composite, {composite, a, b})),
             ResultOriginalsOf(result_of(WpdAgentV3ResultKind::None, {}))}) {
        Check(!nothing.run_id.has_value() && nothing.originals.empty() && nothing.label.empty() && nothing.note.empty() &&
            CheckWpdAgentV3ResultOriginals(nothing, aliases) == nullptr, "the answer that offers nothing is empty and passes the check");
    }
    // What would break a rule is not offered: the Agent never makes an answer that the check refuses.
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {a, b, a})).offered, "three images are not offered");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {a, a})).offered, "two images of one camera are not offered");
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {composite, a})).offered, "an image that is the composite is not offered");
    auto no_camera = a;
    no_camera.camera_alias.reset();
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {no_camera})).offered, "an original without a camera is not offered");
    auto short_digest = a;
    short_digest.sha256.pop_back();
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {short_digest})).offered,
        "an original with a digest of the wrong shape is not offered");
    auto empty_original = a;
    empty_original.bytes = 0U;
    Check(!ResultOriginalsOf(result_of(WpdAgentV3ResultKind::OriginalsOnly, {empty_original})).offered, "an original of no bytes is not offered");
    auto bad_run = result_of(WpdAgentV3ResultKind::OriginalsOnly, {a});
    bad_run.run_id = "not-a-run";
    Check(!ResultOriginalsOf(bad_run).offered, "a result whose run id has the wrong form is not offered");
    // What is offered is written and read back.
    for (const auto& offered : {pair, one_camera_answer}) {
        const auto text = BuildWpdAgentV3ResultOriginalsResponse("wd-8901", offered, aliases);
        const auto received = ParseWpdAgentV3Response(text, Expectation::ForResultOriginals("wd-8901", aliases));
        const auto* payload = received.ok ? std::get_if<WpdAgentV3ResultOriginals>(&received.response.payload) : nullptr;
        Check(payload != nullptr && *payload == offered, "what the Agent offers is read as it was offered", received.violation);
    }
    // The sentence under the button names no camera and no run.
    Check(result_originals_text::kNote.find("CAM") == std::string_view::npos && result_originals_text::kNote.find("run-") == std::string_view::npos,
        "the sentence names no camera and no run");
}

// The names of the operations keep their places, and the answers of the operations before it are what they were: adding the name at the end
// moves no other name, no code and no byte of an answer.
void OperationNamesKeepTheirPlaces(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const std::array<std::string_view, 19> names{"hello", "state", "press", "frame", "compositeFrame", "recordingDestinationPreparation",
        "cameraSettings", "seamView", "afArea", "calibration", "oneCameraCapture", "afAreaJoined", "afAreaMarks", "resultAdjust",
        "resultPreview", "readSendsEnded", "compositeOverlap", "resultOriginals", "rigLayout"};
    Check(kWpdAgentV3OperationNames.size() == names.size(), "the table has the names it had and one more");
    for (std::size_t index = 0; index < names.size() && index < kWpdAgentV3OperationNames.size(); ++index) {
        Check(kWpdAgentV3OperationNames[index] == names[index], "the name keeps its place", names[index]);
        Check(WpdAgentV3OperationName(static_cast<Operation>(index)) == names[index] &&
            WpdAgentV3OperationFromName(names[index]) == static_cast<Operation>(index), "the operation keeps its number", names[index]);
    }
    Check(static_cast<std::size_t>(Operation::RigLayout) == names.size() - 1U, "the new operation is the last");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the presses and the codes keep their size");
    // The success codes before it are the ones they were.
    Check(WpdAgentV3SuccessCode(Operation::ResultAdjust) == "ResultAdjust" && WpdAgentV3SuccessCode(Operation::CompositeFrame) == "CompositeFrame" &&
        WpdAgentV3SuccessCode(Operation::State) == "AgentState" && WpdAgentV3SuccessCode(Operation::ResultPreview) == "ResultPreview" &&
        WpdAgentV3SuccessCode(Operation::ReadSendsEnded) == "SendsEnded" && WpdAgentV3SuccessCode(Operation::CompositeOverlap) == "CompositeOverlap",
        "the success codes keep their names");

    // The answers of resultAdjust, state and compositeFrame are read and written back to the bytes of their samples.
    const auto pinned = [&](std::string_view file, const std::function<Expectation(const std::string&)>& expect) {
        const auto text = ReadFile(fixtures / std::string(file));
        const std::string id = Parse(text).object.at("requestId").string;
        const auto expectation = expect(id);
        const auto received = ParseWpdAgentV3Response(text, expectation);
        Check(received.ok, file, received.violation);
        if (received.ok) Check(Rewrite(received.response, expectation, aliases) == Compact(text), file, "the answer is written as it was");
    };
    pinned("result-adjust-idle.response.json", [](const std::string& id) { return Expectation::ForResultAdjust(id); });
    pinned("state-capture-capturing.response.json", [&](const std::string& id) { return Expectation::ForState(id, aliases); });
    pinned("composite-frame.response.json", [](const std::string& id) { return Expectation::ForCompositeFrame(id); });
    // They are not read as an answer of resultOriginals.
    for (const std::string_view file : {"result-adjust-idle.response.json", "state-capture-capturing.response.json", "composite-frame.response.json"}) {
        const auto text = ReadFile(fixtures / std::string(file));
        const std::string id = Parse(text).object.at("requestId").string;
        Check(!ParseWpdAgentV3Response(text, Expectation::ForResultOriginals(id, aliases)).ok, "an answer of another operation is not an answer of resultOriginals", file);
    }
    // Hello does not name the operation: an old screen is told nothing of it.
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("ResultOriginals") == std::string::npos && hello.find("resultOriginals") == std::string::npos, "hello does not name the operation");
}

// The samples of the section `resultOriginals` of the index (#458): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do, and every file of `reader` refused. The samples are not among the cases, so that the counts and the
// fixed tables of v3 stay as they were.
void CheckResultOriginalsSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("resultOriginals").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::ResultOriginals) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::ResultOriginals), "resultOriginals index names");
    const auto& limits = section.at("limits").object;
    Check(limits.at("minOriginals").string == "1" && limits.at("maxOriginals").string == std::to_string(kWpdAgentV3ResultOriginalsMaxImages),
        "resultOriginals index limits of the list");
    Check(limits.at("minBytes").string == "1" && limits.at("maxBytes").string == std::to_string(kWpdAgentV3MaxCounter) &&
        limits.at("sha256Length").string == "64", "resultOriginals index limits of the size and the digest");
    const auto& texts = section.at("texts").object;
    Check(texts.at("label").string == result_originals_text::kLabel && texts.at("note").string == result_originals_text::kNote,
        "resultOriginals index sentences");
    std::set<std::string> refusal_names;
    for (const auto& item : section.at("refusals").array) refusal_names.insert(item.string);
    Check(refusal_names == std::set<std::string>{"UnsupportedOperation", "UnexpectedField"}, "resultOriginals index refusals");

    // The samples are not among the cases, and hello does not name the operation.
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("result-originals", 0) != 0U, "the resultOriginals samples are not among the cases",
            item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("ResultOriginals") == std::string::npos && hello.find("resultOriginals") == std::string::npos,
        "hello does not name the operation");

    // Every result-originals file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        listed.insert(item.object.at("request").string);
        listed.insert(item.object.at("response").string);
    }
    const auto& reader_cases = section.at("reader").object.at("cases").array;
    for (const auto& item : reader_cases) listed.insert(item.object.at("response").string);
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("result-originals")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the resultOriginals files of the folder are the files of the section", std::to_string(listed.size()) +
        " listed, " + std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> refused_results;
    std::set<std::size_t> offered_sizes;
    std::size_t accepts = 0, refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "resultOriginals sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const WpdAgentV3OptionalParts parts{.result_originals = fields.at("offered").boolean};
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            const std::string result_code = fields.at("resultCode").string;
            Check(fields.at("operation").string == "resultOriginals", id, "the sample is of the operation");
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForResultOriginals(parsed.request_id, aliases));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                ++refusals;
                refused_results.insert(result_code);
                continue;
            }

            // A request that is read: the answer is the originals or a refusal that the Agent answers with when it does not know the operation.
            Check(parsed.request.operation == Operation::ResultOriginals, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.result_code == result_code, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            if (kind == "accept") {
                ++accepts;
                Check(received.response.success, id, "the answer is a success");
                const auto* payload = std::get_if<WpdAgentV3ResultOriginals>(&received.response.payload);
                Check(payload != nullptr && CheckWpdAgentV3ResultOriginals(*payload, aliases) == nullptr, id, "the answer passes the check");
                if (payload != nullptr) {
                    Check(fields.at("originals").string == std::to_string(payload->originals.size()), id, "the number of originals of the index");
                    offered_sizes.insert(payload->originals.size());
                    Check(payload->offered == !payload->originals.empty(), id, "the answer offers when it lists the originals");
                    if (payload->offered) {
                        Check(payload->label == result_originals_text::kLabel && payload->note == result_originals_text::kNote, id,
                            "the sentences of the sample are the ones of the Agent");
                    }
                }
            } else {
                ++refusals;
                refused_results.insert(result_code);
                Check(!received.response.success, id, "the answer is a refusal");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts == 3U && refusals == 2U, "resultOriginals sample counts", std::to_string(accepts) + "/" + std::to_string(refusals));
    Check(offered_sizes == std::set<std::size_t>{0U, 1U, 2U}, "the samples offer two originals, one original and nothing");
    for (const char* needed : {"UnexpectedField", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }

    // The files of `reader`: each is refused by the reader, one rule each.
    Check(reader_cases.size() == 26U, "resultOriginals reader case count", std::to_string(reader_cases.size()));
    const auto expectation = Expectation::ForResultOriginals("wd-8901", aliases);
    for (const auto& item : reader_cases) {
        const auto& file = item.object.at("response").string;
        try {
            Check(item.object.at("readerVerdict").string == "violation", file, "the verdict of the sample");
            const auto text = ReadFile(fixtures / file);
            Check(FixtureTextIsClean(Parse(text)), file, "fixture text");
            const auto received = ParseWpdAgentV3Response(text, expectation);
            Check(!received.ok, file, "the reader refuses the answer");
        } catch (const std::exception& error) {
            Check(false, file, error.what());
        }
    }
}

// ---------------------------------------------------------------------------
// The capture of one camera (optional, #351): the press CaptureOne, the answer to `oneCameraCapture` and the field `oneCamera` of a result
// ---------------------------------------------------------------------------

// The fields of a CaptureOne press after its id, as text so that a test can break one.
std::string OneFields(std::string_view alias = "CAM-A", std::string_view seen = "3") {
    return ",\"cameraAlias\":\"" + std::string(alias) + "\",\"seenSerial\":" + std::string(seen);
}

void CheckOneCameraPress(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    const std::string id = PressId(71);
    const WpdAgentV3OptionalParts offered{.one_camera_capture = true};

    // The fixed tables are the ones before: the press is outside the eleven presses and the seventeen codes, and it is refused with the
    // seven codes of CapturePair.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the capture of one camera is outside the fixed tables");
    Check(std::ranges::find(kWpdAgentV3PressNames, "CaptureOne") == kWpdAgentV3PressNames.end(), "the press table does not hold CaptureOne");
    Check(std::ranges::find(kWpdAgentV3Presses, Press::CaptureOne) == kWpdAgentV3Presses.end(), "the press list does not hold CaptureOne");
    Check(std::ranges::equal(WpdAgentV3PressCodesOf(Press::CaptureOne), WpdAgentV3PressCodesOf(Press::CapturePair)) &&
        WpdAgentV3PressCodesOf(Press::CaptureOne).size() == 7U, "CaptureOne is refused with the seven codes of CapturePair");

    // A request is read with its fields, written back to the same bytes and kept in the payload of the answer.
    const auto request = RecalPressRequest("CaptureOne", id, OneFields());
    const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, offered);
    Check(parsed.ok, "a CaptureOne press is read");
    if (parsed.ok) {
        const auto& read = parsed.request;
        Check(read.operation == Operation::Press && read.press == Press::CaptureOne && read.press_id == id && read.camera_alias == "CAM-A" &&
            read.seen_serial == 3U, "the fields of a CaptureOne press are read");
        Check(BuildWpdAgentV3Request(read) == request, "a CaptureOne press round trips to the same bytes");
        const auto payload = WpdAgentV3PressPayloadOf(read);
        Check(payload.press == Press::CaptureOne && payload.camera_alias == "CAM-A" && payload.seen_serial == 3U,
            "the payload of the answer repeats the fields");
        const auto answer = BuildWpdAgentV3PressResponse(read.request_id, payload);
        Check(answer.find("\"press\":\"CaptureOne\",\"pressId\":\"" + id + "\",\"cameraAlias\":\"CAM-A\",\"seenSerial\":3}") != std::string::npos,
            "the acceptance repeats the press in the order of the document");
        const auto expectation = Expect(read, aliases);
        const auto received = ParseWpdAgentV3Response(answer, expectation);
        Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance is read and written back");
        // The client holds the answer to the press it sent: another camera or another serial is a violation.
        for (const auto& other : {std::pair<std::string, std::uint32_t>{"CAM-B", 3U}, std::pair<std::string, std::uint32_t>{"CAM-A", 4U}}) {
            auto changed = payload;
            changed.camera_alias = other.first;
            changed.seen_serial = other.second;
            Check(!ParseWpdAgentV3Response(BuildWpdAgentV3PressResponse(read.request_id, changed), expectation).ok,
                "an acceptance of another press is a violation");
        }
    }

    // The smallest and the largest serial are inside.
    Check(ParseWpdAgentV3Request(RecalPressRequest("CaptureOne", id, OneFields("CAM-B", "0")), aliases, false, false, false, offered).ok,
        "a seen serial of 0 is inside");
    Check(ParseWpdAgentV3Request(RecalPressRequest("CaptureOne", id, OneFields("CAM-A", "2147483647")), aliases, false, false, false, offered).ok,
        "the largest seen serial is inside");

    const auto refusal = [&](const std::string& text) {
        const auto result = ParseWpdAgentV3Request(text, aliases, false, false, false, offered);
        return result.ok ? std::optional<Rejection>() : std::optional<Rejection>(result.rejection);
    };
    // The order of the refusals: the press (UnknownPress), the exact keys (UnexpectedField), the types and ranges (InvalidFieldType),
    // the id (InvalidPressId), the alias (UnknownCameraAlias).
    Check(refusal(RecalPressRequest("CaptureOne", id)) == Rejection::UnexpectedField, "a press without its fields");
    Check(refusal(RecalPressRequest("CaptureOne", id, ",\"seenSerial\":3")) == Rejection::UnexpectedField, "a press without the camera");
    Check(refusal(RecalPressRequest("CaptureOne", id, ",\"cameraAlias\":\"CAM-A\"")) == Rejection::UnexpectedField, "a press without the seen serial");
    Check(refusal(RecalPressRequest("CaptureOne", id, OneFields() + ",\"seenFrame\":1")) == Rejection::UnexpectedField, "a field of another press");
    Check(refusal(RecalPressRequest("CaptureOne", id, OneFields() + ",\"action\":\"open\"")) == Rejection::UnexpectedField, "a field that is not of the press");
    for (const std::string_view seen : {"-1", "2147483648", "1.5", "\"3\"", "null", "true", "3.0"}) {
        Check(refusal(RecalPressRequest("CaptureOne", id, OneFields("CAM-A", seen))) == Rejection::InvalidFieldType,
            "a seen serial out of its range or of the wrong type", seen);
    }
    Check(refusal(RecalPressRequest("CaptureOne", id, ",\"cameraAlias\":7,\"seenSerial\":3")) == Rejection::InvalidFieldType,
        "a camera alias that is not a string");
    for (const std::string bad : {"short", "ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ", "6161616161616161616161616161616"}) {
        Check(refusal(RecalPressRequest("CaptureOne", bad, OneFields())) == Rejection::InvalidPressId, "a press id that is not valid", bad);
    }
    Check(refusal(RecalPressRequest("CaptureOne", id, OneFields("CAM-Z"))) == Rejection::UnknownCameraAlias, "an alias that is not registered");
    Check(refusal(RecalPressRequest("CaptureOne", id, OneFields("cam-a"))) == Rejection::UnknownCameraAlias, "an alias is exact");
    Check(refusal(RecalPressRequest("CaptureOne", "short", OneFields("CAM-A", "-1"))) == Rejection::InvalidFieldType,
        "the types are judged before the id");
    Check(refusal(RecalPressRequest("CaptureOne", "short", OneFields("CAM-Z"))) == Rejection::InvalidPressId, "the id is judged before the alias");
    // Without the part the press is unknown, whatever its fields; the pair press is not changed by the part.
    const auto unknown = ParseWpdAgentV3Request(request, aliases);
    Check(!unknown.ok && unknown.rejection == Rejection::UnknownPress, "an Agent without the capture of one camera does not know the press");
    const auto none_offered = ParseWpdAgentV3Request(RecalPressRequest("CaptureOne", id, ",\"extra\":1"), aliases);
    Check(!none_offered.ok && none_offered.rejection == Rejection::UnknownPress, "the name is judged before the fields");
    Check(ParseWpdAgentV3Request(RecalPressRequest("CapturePair", id, ",\"seenSerial\":3"), aliases).ok &&
        !ParseWpdAgentV3Request(RecalPressRequest("CapturePair", id, OneFields()), aliases, false, false, false, offered).ok,
        "CapturePair keeps its three fields");

    // The writers refuse a value that the reader would refuse: no refused press is sent and no refused answer is written.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::Press;
    built.press = Press::CaptureOne;
    built.press_id = id;
    built.camera_alias = "CAM-A";
    built.seen_serial = 3U;
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete CaptureOne request is written");
    const auto broken = [&](const std::function<void(WpdAgentV3Request&)>& change) {
        auto copy = built;
        change(copy);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); }) &&
               CalThrows([&] { static_cast<void>(BuildWpdAgentV3PressResponse(copy.request_id, WpdAgentV3PressPayloadOf(copy))); });
    };
    Check(broken([](auto& r) { r.seen_serial = kWpdAgentV3MaxCounter + 1U; }), "a serial past the limit is not written");
    Check(broken([](auto& r) { r.camera_alias = "CAM-a"; }), "an alias of the wrong shape is not written");
    Check(broken([](auto& r) { r.camera_alias.clear(); }), "a press without a camera is not written");
    auto short_id = built;
    short_id.press_id = "short";
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(short_id)); }), "a press id of the wrong shape is not written");

    // The ledger: a CaptureOne press goes to the control table with the other control presses, and its id is single-use.
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::CaptureOne, PressId(1)) == Outcome::Fresh && ledger.ControlSize() == 1U && ledger.StepSize() == 0U &&
        ledger.FocusSize() == 0U && ledger.SettingsSize() == 0U, "a CaptureOne press id goes to the control table");
    Check(ledger.Remember(Press::CapturePair, PressId(1)) == Outcome::AlreadySeen && ledger.Remember(Press::CaptureOne, PressId(1)) == Outcome::AlreadySeen,
        "an id is single-use across the presses");
    Check(ledger.Remember(Press::StepPosition, PressId(2)) == Outcome::Fresh && ledger.Remember(Press::CaptureOne, PressId(2)) == Outcome::AlreadySeen,
        "an id of another table is not reused");
    // The ids that follow the filled range (the control table holds 65,536 ids, so a fixed small id would already be in it).
    const std::uint32_t after_filled_ids = 1000U + static_cast<std::uint32_t>(kWpdAgentV3ControlLedgerCapacity) + 1U;
    for (std::uint32_t i = 0; ledger.ControlSize() < kWpdAgentV3ControlLedgerCapacity; ++i) {
        if (ledger.Remember(Press::CaptureOne, PressId(1000U + i)) != Outcome::Fresh) break;
    }
    Check(ledger.ControlSize() == kWpdAgentV3ControlLedgerCapacity && ledger.Remember(Press::CaptureOne, PressId(after_filled_ids)) == Outcome::TableFull &&
        ledger.Remember(Press::CapturePair, PressId(after_filled_ids + 1U)) == Outcome::TableFull, "a full control table refuses the press and the control presses");
    Check(ledger.Remember(Press::StepPosition, PressId(after_filled_ids + 2U)) == Outcome::Fresh, "a full control table leaves the step table alone");

    // The judgement: the alias is registered, a refusal is one of the seven codes, and another code is a failure that is never sent.
    WpdAgentV3PressLedger fresh;
    auto judged = built;
    const auto taken = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted CaptureOne press is remembered");
    for (const auto code : WpdAgentV3PressCodesOf(Press::CaptureOne)) {
        judged.press_id = PressId(100U + static_cast<std::uint32_t>(code));
        const auto refused = WpdAgentV3JudgePress(judged, fresh, aliases, [&] { return std::optional<Code>(code); });
        Check(refused.rejection == Rejection::PressNotAllowed && refused.code == code, "a code of the press is sent", WpdAgentV3PressCodeName(code));
        const auto bytes = BuildWpdAgentV3PressAnswer(judged, refused);
        Check(ParseWpdAgentV3Response(bytes, Expect(judged, aliases)).ok, "the refusal with a code of the press is read",
            WpdAgentV3PressCodeName(code));
    }
    judged.press_id = PressId(73);
    const auto wrong = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(Code::FocusUnavailable); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code that is not of the press is not sent");
    judged.press_id = PressId(74);
    judged.camera_alias = "CAM-Z";
    const auto stranger = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(stranger.rejection == Rejection::UnknownCameraAlias && !stranger.IdRemembered(), "an alias that is not registered is refused and not remembered");
    const auto reuse = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(reuse.rejection == Rejection::PressAlreadySeen, "the id of a taken press is refused");
}

// The first camera may be shot, the second may not and says why (a reason names no camera: the button is the one place that does).
constexpr const char* kOneCameraReason = "Placeholder reason that the capture is not taken now";

WpdAgentV3OneCameraCapture OneCameraAnswer() {
    return WpdAgentV3OneCameraCapture{{
        {"CAM-A", "Placeholder button that shoots CAM-A only", true, ""},
        {"CAM-B", "Placeholder button that shoots CAM-B only", false, kOneCameraReason}}};
}

bool OneCameraWriterRefuses(const WpdAgentV3OneCameraCapture& answer) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3OneCameraCaptureResponse("wd-8301", answer)); });
}

std::string OneCameraBreak(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    if (at == std::string::npos) throw std::logic_error("the test text has no " + std::string(from));
    text.replace(at, from.size(), to);
    return text;
}

void CheckOneCameraAnswer(const std::vector<std::string>& aliases) {
    const std::string id = "wd-8301";
    const auto expectation = Expectation::ForOneCameraCapture(id, aliases);

    Check(WpdAgentV3OperationName(Operation::OneCameraCapture) == "oneCameraCapture" &&
        WpdAgentV3OperationFromName("oneCameraCapture") == Operation::OneCameraCapture &&
        WpdAgentV3SuccessCode(Operation::OneCameraCapture) == "OneCameraCapture" && kWpdAgentV3ResultOneCameraCapture == "OneCameraCapture" &&
        !WpdAgentV3OperationFromName("OneCameraCapture"), "the names of the operation and of its answer");

    // A valid answer is written, read and written back to the same bytes.
    const auto good = OneCameraAnswer();
    Check(CheckWpdAgentV3OneCameraCapture(good) == nullptr, "the answer of the test passes the check");
    const auto bytes = BuildWpdAgentV3OneCameraCaptureResponse(id, good);
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "OneCameraCapture", "a oneCameraCapture answer is read", read.violation);
    if (read.ok) {
        const auto* payload = std::get_if<WpdAgentV3OneCameraCapture>(&read.response.payload);
        Check(payload != nullptr && payload->cameras.size() == 2U && payload->cameras[0].alias == "CAM-A" &&
            payload->cameras[0].button == good.cameras[0].button && payload->cameras[1].alias == "CAM-B", "the answer is read as it was written");
        Check(payload != nullptr && payload->cameras.size() == 2U && payload->cameras[0].capture_allowed && payload->cameras[0].capture_reason.empty() &&
            !payload->cameras[1].capture_allowed && payload->cameras[1].capture_reason == kOneCameraReason,
            "the capture of each camera is read as it was written: allowed with no reason, not allowed with its reason");
        Check(Rewrite(read.response, expectation, aliases) == bytes, "a oneCameraCapture answer round trips to the same bytes");
    }
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForSeamView(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForAfArea(id, aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForCalibration(id)).ok, "the answer is not the answer of another operation");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForOneCameraCapture("wd-8302", aliases)).ok, "an answer for another request id is refused");
    Check(bytes.find("\"capture\":{\"allowed\":true,\"reason\":\"\"}") != std::string::npos &&
        bytes.find(std::string("\"capture\":{\"allowed\":false,\"reason\":\"") + kOneCameraReason + "\"}") != std::string::npos,
        "each camera carries its capture: the keys allowed and reason, in that order, after the button");

    // A subset in the order of hello is an answer; another order, a camera twice, a stranger, none and too many are not.
    WpdAgentV3OneCameraCapture subset{{good.cameras[1]}};
    Check(!OneCameraWriterRefuses(subset) && ParseWpdAgentV3Response(BuildWpdAgentV3OneCameraCaptureResponse(id, subset), expectation).ok,
        "a camera that is left out is an answer");
    auto reversed = good;
    std::swap(reversed.cameras[0], reversed.cameras[1]);
    Check(!OneCameraWriterRefuses(reversed) && !ParseWpdAgentV3Response(BuildWpdAgentV3OneCameraCaptureResponse(id, reversed), expectation).ok,
        "cameras in another order than hello are a violation");
    auto stranger = good;
    stranger.cameras[1] = {"CAM-Z", "Placeholder button that shoots CAM-Z only", true, ""};
    Check(!OneCameraWriterRefuses(stranger) && !ParseWpdAgentV3Response(BuildWpdAgentV3OneCameraCaptureResponse(id, stranger), expectation).ok,
        "a camera that is not registered is a violation");
    auto twice = good;
    twice.cameras[1] = {"CAM-A", "Placeholder button that shoots CAM-A only", true, ""};
    Check(OneCameraWriterRefuses(twice), "a camera given twice is not written");
    Check(OneCameraWriterRefuses(WpdAgentV3OneCameraCapture{}), "an answer without a camera is not written");
    WpdAgentV3OneCameraCapture many;
    many.cameras.assign(kWpdAgentMaxCameras + 1U, good.cameras[0]);
    Check(OneCameraWriterRefuses(many), "more cameras than the limit are not written");

    // The rules that the answer decides alone are refused by the writer.
    const std::vector<std::pair<std::string, std::function<void(WpdAgentV3OneCameraCapture&)>>> breaks{
        {"an alias of the wrong shape", [](auto& a) { a.cameras[0].alias = "cam-a"; }},
        {"an empty button", [](auto& a) { a.cameras[0].button.clear(); }},
        {"a button that names no camera", [](auto& a) { a.cameras[0].button = "Placeholder button that shoots one camera"; }},
        {"a button that names another camera", [](auto& a) { a.cameras[0].button = "Placeholder button that shoots CAM-B only"; }},
        {"a button that names two cameras", [](auto& a) { a.cameras[0].button = "Placeholder button that shoots CAM-A and CAM-B"; }},
        {"a button that names its camera in another case", [](auto& a) { a.cameras[0].button = "Placeholder button that shoots cam-a only"; }},
        {"a button with a time", [](auto& a) { a.cameras[0].button = "Placeholder button for CAM-A at 10:25"; }},
        {"a button with a date", [](auto& a) { a.cameras[0].button = "Placeholder button for CAM-A on 2026-12-09"; }},
        {"a button past the byte limit", [](auto& a) { a.cameras[0].button = "CAM-A" + std::string(kWpdAgentMaxTextBytes, 'z'); }},
        {"a capture that is allowed and has a reason", [](auto& a) { a.cameras[0].capture_reason = kOneCameraReason; }},
        {"a capture that is not allowed and has no reason", [](auto& a) { a.cameras[1].capture_reason.clear(); }},
        {"a reason that names a camera", [](auto& a) { a.cameras[1].capture_reason = "Placeholder reason about CAM-A"; }},
        {"a reason that names a camera in another case", [](auto& a) { a.cameras[1].capture_reason = "Placeholder reason about cam-b"; }},
        {"a reason with a time", [](auto& a) { a.cameras[1].capture_reason = "Placeholder reason since 10:25"; }},
        {"a reason with a date", [](auto& a) { a.cameras[1].capture_reason = "Placeholder reason since 2026-12-09"; }},
        {"a reason with a run id", [](auto& a) { a.cameras[1].capture_reason = "Placeholder reason of run-12-3"; }},
        {"a reason past the byte limit", [](auto& a) { a.cameras[1].capture_reason = std::string(kWpdAgentMaxTextBytes + 1U, 'z'); }},
    };
    for (const auto& [name, change] : breaks) {
        auto answer = good;
        change(answer);
        Check(CheckWpdAgentV3OneCameraCapture(answer) != nullptr && OneCameraWriterRefuses(answer), "the writer refuses", name);
    }
    // The names in a button are counted at every start position, so names that overlap (CAM-CAM-A) are both counted. The table is the
    // same as the one in the C# codec's test (OneCameraButtonNamesAreCountedAtEveryPositionAsync); only ASCII letters make a name, so
    // characters that fold to an ASCII letter in another alphabet are not part of one. Three cameras are registered so that CAM-C has a button.
    {
        const std::vector<std::string> three{"CAM-A", "CAM-B", "CAM-C"};
        const auto three_expectation = Expectation::ForOneCameraCapture(id, three);
        const std::string kelvin = "\xE2\x84\xAA";  // U+212A KELVIN SIGN
        const std::string long_s = "\xC5\xBF";        // U+017F LATIN SMALL LETTER LONG S
        struct NameCase {
            std::string alias;
            std::string button;
            bool accepted;
        };
        const std::vector<NameCase> names{
            {"CAM-C", "Placeholder CAM-CAM-A", false},
            {"CAM-A", "Placeholder CAM-CAM-A", false},
            {"CAM-C", "Placeholder cam-c only", false},
            {"CAM-C", "Placeholder CAM-c only", false},
            {"CAM-C", "Placeholder CAM- only", false},
            {"CAM-C", "Placeholder CAM-7 only", false},
            {"CAM-C", "Placeholder CAM-" + kelvin + " only", false},
            {"CAM-C", "Placeholder CAM-" + long_s + " only", false},
            {"CAM-C", "Placeholder CAM-A CAM-C", false},
            {"CAM-C", "Placeholder CAM-CAM-C", true},
            {"CAM-C", "Placeholder CAM-C CAM-7", true},
            {"CAM-C", "Placeholder CAM-C and CAM-", true},
            {"CAM-C", "Placeholder CAM-C CAM-" + kelvin, true},
            {"CAM-C", "Placeholder CAM-" + long_s + " CAM-C", true},
            {"CAM-C", "Placeholder " + kelvin + "CAM-C" + long_s, true},
            {"CAM-C", "CAM-C", true},
        };
        for (const auto& [alias, button, accepted] : names) {
            const WpdAgentV3OneCameraCapture answer{{{alias, button, true, ""}}};
            if (accepted) {
                Check(CheckWpdAgentV3OneCameraCapture(answer) == nullptr && !OneCameraWriterRefuses(answer) &&
                        ParseWpdAgentV3Response(BuildWpdAgentV3OneCameraCaptureResponse(id, answer), three_expectation).ok,
                    "a button with only its own name is written and read", button);
            } else {
                const std::string plain = "Placeholder button that shoots " + alias + " only";
                const auto good_bytes = BuildWpdAgentV3OneCameraCaptureResponse(id, WpdAgentV3OneCameraCapture{{{alias, plain, true, ""}}});
                Check(CheckWpdAgentV3OneCameraCapture(answer) != nullptr && OneCameraWriterRefuses(answer) &&
                        !ParseWpdAgentV3Response(OneCameraBreak(good_bytes, plain, button), three_expectation).ok,
                    "a button with another name or none is refused by the writer and the reader", button);
            }
        }
    }

    // A reason may be any display sentence, however it ends; the reason of a camera is the one the Agent says for the press it would refuse.
    auto long_reason = good;
    // The letter is not a hex digit: a run of 32 hex digits is an identifier and is never a sentence.
    long_reason.cameras[1].capture_reason = std::string(kWpdAgentMaxTextBytes, 'z');
    Check(CheckWpdAgentV3OneCameraCapture(long_reason) == nullptr && !OneCameraWriterRefuses(long_reason), "a reason of the byte limit is written");
    auto both_refused = good;
    both_refused.cameras[0].capture_allowed = false;
    both_refused.cameras[0].capture_reason = kOneCameraReason;
    auto both_allowed = good;
    both_allowed.cameras[1].capture_allowed = true;
    both_allowed.cameras[1].capture_reason.clear();
    for (const auto* each : {&both_refused, &both_allowed}) {
        Check(CheckWpdAgentV3OneCameraCapture(*each) == nullptr && !OneCameraWriterRefuses(*each) &&
                ParseWpdAgentV3Response(BuildWpdAgentV3OneCameraCaptureResponse(id, *each), expectation).ok,
            "every camera allowed, or every camera not allowed, is an answer");
    }

    // A button may name its camera more than once, and may name it anywhere in the sentence.
    auto twice_named = good;
    twice_named.cameras[0].button = "CAM-A: shoot CAM-A only";
    Check(CheckWpdAgentV3OneCameraCapture(twice_named) == nullptr && !OneCameraWriterRefuses(twice_named), "a button may name its camera twice");

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field in the payload", OneCameraBreak(bytes, "{\"cameras\"", "{\"extra\":1,\"cameras\"")},
        {"an unknown field of a camera", OneCameraBreak(bytes, "{\"alias\":\"CAM-A\"", "{\"extra\":1,\"alias\":\"CAM-A\"")},
        {"an allowed flag of a camera", OneCameraBreak(bytes, "{\"alias\":\"CAM-A\"", "{\"allowed\":true,\"alias\":\"CAM-A\"")},
        {"a camera without its capture", OneCameraBreak(bytes, ",\"capture\":{\"allowed\":true,\"reason\":\"\"}", "")},
        {"a capture that is not an object", OneCameraBreak(bytes, "\"capture\":{\"allowed\":true,\"reason\":\"\"}", "\"capture\":true")},
        {"a field added to a capture", OneCameraBreak(bytes, "\"capture\":{\"allowed\":true", "\"capture\":{\"extra\":1,\"allowed\":true")},
        {"a capture without allowed", OneCameraBreak(bytes, "{\"allowed\":true,\"reason\":\"\"}", "{\"reason\":\"\"}")},
        {"a capture without reason", OneCameraBreak(bytes, "{\"allowed\":true,\"reason\":\"\"}", "{\"allowed\":true}")},
        {"an allowed that is not a boolean", OneCameraBreak(bytes, "\"allowed\":true,\"reason\":\"\"", "\"allowed\":1,\"reason\":\"\"")},
        {"a reason that is not a string", OneCameraBreak(bytes, "\"allowed\":true,\"reason\":\"\"", "\"allowed\":true,\"reason\":null")},
        {"a capture that is allowed and has a reason",
            OneCameraBreak(bytes, "\"allowed\":true,\"reason\":\"\"", std::string("\"allowed\":true,\"reason\":\"") + kOneCameraReason + "\"")},
        {"a capture that is not allowed and has no reason",
            OneCameraBreak(bytes, std::string("\"allowed\":false,\"reason\":\"") + kOneCameraReason + "\"", "\"allowed\":false,\"reason\":\"\"")},
        {"a reason that names a camera", OneCameraBreak(bytes, kOneCameraReason, "Placeholder reason about CAM-A")},
        {"a reason with a time", OneCameraBreak(bytes, kOneCameraReason, "Placeholder reason since 10:25")},
        {"a camera list that is not an array", OneCameraBreak(bytes, "\"cameras\":[", "\"cameras\":{\"x\":[")},
        {"a button that is not a string", OneCameraBreak(bytes, "\"button\":\"Placeholder button that shoots CAM-A only\"", "\"button\":5")},
        {"an alias that is not a string", OneCameraBreak(bytes, "\"alias\":\"CAM-A\"", "\"alias\":1")},
        {"a button of another camera", OneCameraBreak(bytes, "shoots CAM-A only", "shoots CAM-B only")},
        {"a button in lower case", OneCameraBreak(bytes, "shoots CAM-A only", "shoots cam-a only")},
        {"a camera list that is empty", "{\"schemaVersion\":\"" + std::string(kWpdAgentV3SchemaVersion) + "\",\"simulation\":false,\"marker\":\"" +
            std::string(kWpdAgentMarker) + "\",\"requestId\":\"" + id + "\",\"success\":true,\"resultCode\":\"OneCameraCapture\",\"payload\":{\"cameras\":[]}}"},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. The operation has no press
    // and no camera, so a refusal of another operation is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }

    // The operation takes no field: it is read with an empty payload only, and only when the Agent offers it.
    const WpdAgentV3OptionalParts offered{.one_camera_capture = true};
    Check(ParseWpdAgentV3Request(RecalOperationRequest("oneCameraCapture", "{}"), aliases, false, false, false, offered).ok,
        "the operation is read with an empty payload");
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("oneCameraCapture", "{\"cameraAlias\":\"CAM-A\"}"), aliases, false, false, false, offered);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a camera selector is refused");
    const auto not_offered = ParseWpdAgentV3Request(RecalOperationRequest("oneCameraCapture", "{}"), aliases);
    Check(!not_offered.ok && not_offered.rejection == Rejection::UnsupportedOperation, "an Agent without the part does not know the operation");
}

// The result of a state with the field `oneCamera` (#351): read and written under the rules of a result of one camera, and a result
// without the field as it always was.
struct OneCameraStateSample {
    const char* file;
    bool saved;
    const char* alias;
};

void CheckOneCameraResult(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto state_request = ParseWpdAgentV3Request(ReadFile(fixtures / "state.request.json"), aliases);
    Check(state_request.ok, "the state request is read");
    if (!state_request.ok) return;
    const auto state = Expect(state_request.request, aliases);
    const auto request_id = state_request.request.request_id;

    // The three results of one camera are read, and written back to the same bytes.
    for (const OneCameraStateSample& sample : {OneCameraStateSample{"one-camera-state-saved.response.json", true, "CAM-A"},
             OneCameraStateSample{"one-camera-state-saved-camera-b.response.json", true, "CAM-B"},
             OneCameraStateSample{"one-camera-state-not-saved.response.json", false, "CAM-A"}}) {
        const auto text = ReadFile(fixtures / sample.file);
        const auto read = ParseWpdAgentV3Response(text, state);
        Check(read.ok, sample.file, read.violation);
        if (!read.ok) continue;
        Check(Rewrite(read.response, state, aliases) == Compact(text), sample.file, "byte round trip");
        const auto* payload = std::get_if<WpdAgentV3StatePayload>(&read.response.payload);
        Check(payload != nullptr && payload->capture.result.has_value(), sample.file, "the state holds a result");
        if (payload == nullptr || !payload->capture.result) continue;
        const auto& result = *payload->capture.result;
        Check(result.one_camera == std::string(sample.alias) && result.choices == std::vector<WpdAgentV3Choice>{WpdAgentV3Choice::Retake} &&
            result.warnings.empty() && !result.seam_column.has_value() && !result.record.gate.has_value() && !result.record.tolerance.has_value() &&
            result.record.decision == WpdAgentV3RecordDecision::None && result.record.photo_correction == WpdAgentV3PhotoCorrection::NotGiven &&
            !result.record.over_line, sample.file, "the fields of a result of one camera");
        Check(sample.saved ? result.kind == WpdAgentV3ResultKind::OriginalsOnly && result.images.size() == 1U &&
                                 result.images[0].role == WpdAgentV3ImageRole::Original && result.images[0].camera_alias == std::string(sample.alias)
                           : result.kind == WpdAgentV3ResultKind::None && result.images.empty(),
            sample.file, "a saved result is one original of the camera, a result that is not saved is none");
        Check(text.find("noComposite") != std::string::npos, sample.file, "the row kind noComposite is read");

        // The writer refuses what the reader refuses: no result of one camera that breaks a rule is written.
        const auto writer_refuses = [&](const std::function<void(WpdAgentV3Result&)>& change) {
            auto copy = *payload;
            change(*copy.capture.result);
            return CalThrows([&] { static_cast<void>(BuildWpdAgentV3StateResponse(request_id, copy, aliases)); });
        };
        Check(!writer_refuses([](auto&) {}), sample.file, "the unchanged result is written");
        Check(writer_refuses([](auto& r) { r.choices.push_back(WpdAgentV3Choice::Output); }), sample.file, "the writer refuses an output choice");
        Check(writer_refuses([](auto& r) { r.choices.push_back(WpdAgentV3Choice::Calibrate); }), sample.file, "the writer refuses a calibrate choice");
        Check(writer_refuses([](auto& r) { r.choices.clear(); }), sample.file, "the writer refuses a result without the retake choice");
        Check(writer_refuses([](auto& r) { r.seam_column = 5U; }), sample.file, "the writer refuses a seam column");
        Check(writer_refuses([](auto& r) { r.warnings.push_back(WpdAgentV3Warning{}); }), sample.file, "the writer refuses a warning");
        Check(writer_refuses([](auto& r) { r.record.photo_correction = WpdAgentV3PhotoCorrection::Corrected; }), sample.file,
            "the writer refuses a photo correction");
        Check(writer_refuses([](auto& r) { r.record.decision = WpdAgentV3RecordDecision::Accepted; }), sample.file, "the writer refuses a composite decision");
        Check(writer_refuses([](auto& r) { r.record.over_line = true; }), sample.file, "the writer refuses an over line");
        Check(writer_refuses([](auto& r) { r.kind = WpdAgentV3ResultKind::Composite; }), sample.file, "the writer refuses a composite");
        Check(writer_refuses([](auto& r) { r.one_camera = "CAM-Z"; }), sample.file, "the writer refuses a camera that is not registered");
        Check(writer_refuses([](auto& r) { r.one_camera = "cam-a"; }), sample.file, "the writer refuses an alias of the wrong shape");
        Check(writer_refuses([&](auto& r) {
            WpdAgentV3Image other;
            other.role = WpdAgentV3ImageRole::Original;
            other.camera_alias = std::string(sample.alias) == "CAM-A" ? "CAM-B" : "CAM-A";
            other.sha256 = std::string(64, 'a');
            other.bytes = 10U;
            r.images.push_back(other);
        }), sample.file, "the writer refuses a second original");
        Check(writer_refuses([&](auto& r) {
            r.kind = sample.saved ? WpdAgentV3ResultKind::None : WpdAgentV3ResultKind::OriginalsOnly;
        }), sample.file, "the writer refuses a kind that does not fit the images");
    }

    // The violations written by hand are refused by the reader.
    const std::array<std::pair<const char*, const char*>, 10> violations{{
        {"one-camera-state-invalid-output-choice.response.json", "an output choice"},
        {"one-camera-state-invalid-calibrate-choice.response.json", "a calibrate choice"},
        {"one-camera-state-invalid-two-originals.response.json", "the originals of both cameras"},
        {"one-camera-state-invalid-other-camera-original.response.json", "the original of another camera"},
        {"one-camera-state-invalid-unregistered-camera.response.json", "a camera that is not registered"},
        {"one-camera-state-invalid-seam-column.response.json", "a seam column"},
        {"one-camera-state-invalid-none-with-image.response.json", "kind none with an image"},
        {"one-camera-state-invalid-originals-only-without-image.response.json", "originalsOnly without the original"},
        {"one-camera-state-invalid-photo-correction.response.json", "a photo correction"},
        {"one-camera-state-invalid-composite-kind.response.json", "a composite"}}};
    for (const auto& [file, name] : violations) {
        const auto read = ParseWpdAgentV3Response(ReadFile(fixtures / file), state);
        Check(!read.ok && read.verdict == WpdAgentV3ReaderVerdict::Violation, file, name);
    }

    // The same breaks by mutation of the saved sample, and the field itself.
    const auto mutate = [&](const char* name, const std::function<void(JsonValue&)>& change) {
        CheckMutation(fixtures, "one-camera-state-saved.response.json", state, name, [&](JsonValue& root) { change(At(root, {"payload", "capture", "result"})); });
    };
    mutate("oneCamera is a number", [](JsonValue& r) { r.object["oneCamera"] = Value(JsonKind::number, "1"); });
    mutate("oneCamera is empty", [](JsonValue& r) { r.object["oneCamera"] = Value(JsonKind::string, ""); });
    mutate("oneCamera is in lower case", [](JsonValue& r) { r.object["oneCamera"] = Value(JsonKind::string, "cam-a"); });
    mutate("oneCamera is not registered", [](JsonValue& r) { r.object["oneCamera"] = Value(JsonKind::string, "CAM-Z"); });
    mutate("oneCamera names the other camera than the original", [](JsonValue& r) { r.object["oneCamera"] = Value(JsonKind::string, "CAM-B"); });
    mutate("a result of one camera has another key", [](JsonValue& r) { r.object["extra"] = Value(JsonKind::number, "1"); });
    mutate("a result of one camera without the images key", [](JsonValue& r) { r.object.erase("images"); });
    // The rules of a result of one camera that CheckResult has no row for (an originals-only result may offer calibrate; a decision, a photo
    // correction and an over line are not checked outside a composite), so that only the rule of one camera refuses each row below.
    mutate("a result of one camera offers calibrate", [](JsonValue& r) { At(r, {"choices"}).array.push_back(Value(JsonKind::string, "calibrate")); });
    mutate("a result of one camera has the decision of a composite", [](JsonValue& r) { At(r, {"record"}).object["decision"] = Value(JsonKind::string, "accepted"); });
    mutate("a result of one camera has a photo correction", [](JsonValue& r) { At(r, {"record"}).object["photoCorrection"] = Value(JsonKind::string, "corrected"); });
    mutate("a result of one camera is over the line", [](JsonValue& r) { At(r, {"record", "overLine"}) = Value(JsonKind::boolean, {}, true); });
    // A composite is read as it was; the same composite that names a camera is the one thing that only the rule of one camera refuses.
    CheckMutation(fixtures, "state-capture-composite-warning.response.json", state, "a composite names one camera",
        [](JsonValue& root) { At(root, {"payload", "capture", "result"}).object["oneCamera"] = Value(JsonKind::string, "CAM-A"); });

    // A result without the field is the one it always was: the same keys, the same rules, the same bytes, and no word of the field.
    for (const char* file : {"state-capture-originals-only.response.json", "state-capture-no-condition.response.json",
             "state-capture-composite-warning.response.json"}) {
        const auto text = ReadFile(fixtures / file);
        const auto read = ParseWpdAgentV3Response(text, state);
        Check(read.ok, file, read.violation);
        if (!read.ok) continue;
        const auto* payload = std::get_if<WpdAgentV3StatePayload>(&read.response.payload);
        Check(payload != nullptr && payload->capture.result.has_value() && !payload->capture.result->one_camera.has_value(), file,
            "no camera in a result of a pair");
        const auto bytes = Rewrite(read.response, state, aliases);
        Check(bytes == Compact(text) && bytes.find("oneCamera") == std::string::npos, file, "a result of a pair is written as it was");
    }
    // The rules of a result without the field are not loosened: an originals-only result may still offer calibrate and hold both
    // originals, and the output choice and a seam column are still refused where they were.
    {
        const auto read = ParseWpdAgentV3Response(ReadFile(fixtures / "state-capture-originals-only.response.json"), state);
        const auto* payload = read.ok ? std::get_if<WpdAgentV3StatePayload>(&read.response.payload) : nullptr;
        Check(payload != nullptr && payload->capture.result && payload->capture.result->kind == WpdAgentV3ResultKind::OriginalsOnly &&
            payload->capture.result->images.size() == 2U, "an originals-only result of a pair holds both originals");
        const auto no_condition = ParseWpdAgentV3Response(ReadFile(fixtures / "state-capture-no-condition.response.json"), state);
        const auto* ncp = no_condition.ok ? std::get_if<WpdAgentV3StatePayload>(&no_condition.response.payload) : nullptr;
        Check(ncp != nullptr && ncp->capture.result && ncp->capture.result->kind == WpdAgentV3ResultKind::OriginalsOnly &&
            std::ranges::find(ncp->capture.result->choices, WpdAgentV3Choice::Calibrate) != ncp->capture.result->choices.end(),
            "an originals-only result of a pair may offer calibrate");
    }
    CheckMutation(fixtures, "state-capture-originals-only.response.json", state, "a result of a pair still refuses the output choice",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "choices"}).array.push_back(Value(JsonKind::string, "output")); });
    CheckMutation(fixtures, "state-capture-originals-only.response.json", state, "a result of a pair still refuses a seam column",
        [](JsonValue& root) { At(root, {"payload", "capture", "result"}).object["seamColumn"] = Value(JsonKind::number, "5"); });
}

// The samples of the section `oneCamera` of the index (#351): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckOneCameraSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("oneCamera").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::OneCameraCapture) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::OneCameraCapture) &&
        section.at("press").string == WpdAgentV3PressName(Press::CaptureOne) && section.at("resultField").string == "oneCamera" &&
        section.at("resultRowKind").string == "noComposite", "oneCamera index names");
    std::vector<std::string_view> own_codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::CaptureOne)) own_codes.push_back(WpdAgentV3PressCodeName(code));
    Check(std::ranges::equal(Strings(section.at("pressNotAllowedCodes")), own_codes), "oneCamera index codes");
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "oneCamera index limit", key);
    };
    limit("maxCameras", kWpdAgentMaxCameras);
    limit("maxFrameDimension", kWpdAgentMaxFrameDimension);
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the part.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the capture of one camera is outside the fixed tables");
    const auto& cases = index.object.at("cases").array;
    std::size_t accepts = 0, refusals = 0, readers = 0;
    for (const auto& item : cases) {
        Check(item.object.at("id").string.rfind("one-camera", 0) != 0U, "the oneCamera samples are not among the cases", item.object.at("id").string);
        const auto& kind = item.object.at("kind").string;
        (kind == "accept" ? accepts : kind == "refuse" ? refusals : readers) += 1;
    }
    Check(cases.size() == 80U && accepts == 48U && refusals == 30U && readers == 2U, "the cases are the 80 cases before",
        std::to_string(cases.size()) + "=" + std::to_string(accepts) + "+" + std::to_string(refusals) + "+" + std::to_string(readers));
    for (const auto press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string, "the press table of hello does not hold CaptureOne", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("CaptureOne") == std::string::npos && hello.find("oneCameraCapture") == std::string::npos, "hello does not name the capture of one camera");

    // Every oneCamera file of the folder is listed once, and every listed file is there. A state sample reads the state request
    // of the cases (state.request.json): it is a file of the folder that is not a oneCamera file, and it must be there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        for (const auto* field : {"request", "response"}) {
            const auto& name = item.object.at(field).string;
            if (name.starts_with("one-camera")) listed.insert(name);
            else Check(fs::exists(fixtures / name), "a listed file that is not a oneCamera file is in the folder", name);
        }
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("one-camera")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the oneCamera files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    const WpdAgentV3PressPayload stand_in{.press = Press::CaptureOne, .press_id = PressId(1)};
    std::set<std::string> ids;
    std::set<std::string> codes;
    std::set<std::string> refused_results;
    std::size_t answers = 0, answer_violations = 0, read_refusals = 0, press_accepts = 0, press_refusals = 0, states = 0, state_violations = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "oneCamera sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const auto& operation = fields.at("operation").string;
            const bool is_press = operation == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            // One violation answer carries the forbidden sentence on purpose (a time in a reason): it is the point of that sample, and it
            // is the only answer that is not asked to be clean.
            if (id != "one-camera-invalid-capture-reason-time") Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const std::string result_code = fields.at("resultCode").string;

            if (operation == "state") {
                const auto parsed = ParseWpdAgentV3Request(request, aliases);
                Check(parsed.ok, id, "the state request is read");
                const auto expectation = Expect(parsed.request, aliases);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                if (kind == "violation") {
                    ++state_violations;
                    Check(!received.ok && received.verdict == WpdAgentV3ReaderVerdict::Violation, id, "a violation is refused by the reader");
                } else {
                    ++states;
                    Check(kind == "accept" && received.ok, id, received.violation);
                    if (received.ok) Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                }
                continue;
            }

            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, WpdAgentV3OptionalParts{.one_camera_capture = offered});
            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto expectation = is_press ? Expectation::ForPress(parsed.request_id, stand_in)
                                                  : Expectation::ForOneCameraCapture(parsed.request_id, aliases);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                (is_press ? press_refusals : read_refusals) += 1;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind != "refuse" || result_code == "PressNotAllowed" || result_code == "PressAlreadySeen", id,
                "a refused request that is read is refused by the session or the ledger");
            Check(WpdAgentV3OperationName(parsed.request.operation) == operation, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);

            if (!is_press) {
                if (kind == "violation") {
                    ++answer_violations;
                    Check(!received.ok && received.verdict == WpdAgentV3ReaderVerdict::Violation, id, "a violation is refused by the reader");
                    continue;
                }
                Check(kind == "accept" && received.ok, id, received.violation);
                if (!received.ok) continue;
                ++answers;
                Check(received.response.success && received.response.result_code == result_code, id, "response code");
                Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                const auto* one_camera = std::get_if<WpdAgentV3OneCameraCapture>(&received.response.payload);
                Check(one_camera != nullptr && CheckWpdAgentV3OneCameraCapture(*one_camera) == nullptr, id, "the answer passes the check");
                Check(!ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id,
                    "the answer is not the answer of another operation");
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::CaptureOne, id, "the press is a CaptureOne");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (const auto after = fields.find("after"); after != fields.end()) {
                for (const auto& predecessor : Strings(after->second)) {
                    const auto before = std::ranges::find_if(section.at("cases").array, [&](const JsonValue& row) {
                        return row.object.at("id").string == predecessor;
                    });
                    if (before == section.at("cases").array.end()) throw std::logic_error("unknown fixture predecessor");
                    const auto prior = ParseWpdAgentV3Request(ReadFile(fixtures / before->object.at("request").string), aliases,
                        false, false, false, WpdAgentV3OptionalParts{.one_camera_capture = true});
                    if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                    bool prior_refused = true;
                    Check(JudgeRecalibration(prior.request, ledger, aliases, std::nullopt, prior_refused) ==
                        Compact(ReadFile(fixtures / before->object.at("response").string)) && !prior_refused, id, "predecessor judgment");
                }
            }
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(received.response.success && result_code == "PressAccepted" && repeated != nullptr &&
                    repeated->press == Press::CaptureOne && repeated->camera_alias == parsed.request.camera_alias &&
                    repeated->seen_serial == parsed.request.seen_serial, id, "the acceptance repeats the press");
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            const auto code = fields.find("code");
            const std::optional<Code> session_refusal = code == fields.end() ? std::nullopt : WpdAgentV3PressCodeFromName(code->second.string);
            Check(code == fields.end() || session_refusal.has_value(), id, "the code of the sample is a code");
            Check(JudgeRecalibration(parsed.request, ledger, aliases, session_refusal, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code, id, "the refusal is read");
            if (code != fields.end()) {
                Check(result_code == "PressNotAllowed", id, "only PressNotAllowed has a code");
                const auto* payload = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
                Check(payload != nullptr && payload->code == session_refusal, id, "the code is read");
                codes.insert(code->second.string);
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(answers == 4U && answer_violations == 17U && read_refusals == 2U && press_accepts == 2U && press_refusals == 18U && states == 3U &&
        state_violations == 10U, "oneCamera sample counts",
        std::to_string(answers) + "/" + std::to_string(answer_violations) + "/" + std::to_string(read_refusals) + "/" +
        std::to_string(press_accepts) + "/" + std::to_string(press_refusals) + "/" + std::to_string(states) + "/" + std::to_string(state_violations));
    Check(codes.size() == own_codes.size(), "every code of the press has a refusal");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen",
             "PressNotAllowed", "UnsupportedOperation", "UnknownCameraAlias"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// The hand adjustment of the result screen (optional, #445): the operation `resultAdjust`, the press `AdjustResult` and the `revision` of
// a result
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kAdjustParts{.result_adjust = true};

using AdjustAction = WpdAgentV3ResultAdjustAction;

// The fields of an AdjustResult press after its id, as text so that a test can break one. A step names a direction and a size; a reset
// and a remake name neither.
std::string AdjustFields(std::string_view action, bool with_step_fields, std::string_view run = "\"run-111-1\"", std::string_view serial = "3",
    std::string_view direction = "\"right\"", std::string_view size = "\"fine\"") {
    std::string fields = ",\"action\":\"" + std::string(action) + "\",\"runId\":" + std::string(run) + ",\"seenAdjustSerial\":" + std::string(serial);
    if (with_step_fields) fields += ",\"direction\":" + std::string(direction) + ",\"size\":" + std::string(size);
    return fields;
}

void CheckResultAdjustPress(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    const std::string id = PressId(91);

    // The names and the tables: the press and the operation are outside the fixed tables, which keep their size.
    Check(WpdAgentV3PressName(Press::AdjustResult) == "AdjustResult" && kWpdAgentV3AdjustResultPressName == "AdjustResult" &&
        WpdAgentV3PressFromName("AdjustResult") == Press::AdjustResult && !WpdAgentV3PressFromName("adjustResult") &&
        !WpdAgentV3PressFromName("ResultAdjust"), "the press name is exact");
    Check(WpdAgentV3OperationName(Operation::ResultAdjust) == "resultAdjust" && WpdAgentV3OperationFromName("resultAdjust") == Operation::ResultAdjust &&
        WpdAgentV3SuccessCode(Operation::ResultAdjust) == "ResultAdjust" && kWpdAgentV3ResultResultAdjust == "ResultAdjust" &&
        !WpdAgentV3OperationFromName("ResultAdjust") && !WpdAgentV3OperationFromName("AdjustResult"), "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[13] == "resultAdjust" &&
        static_cast<std::size_t>(Operation::ResultAdjust) == static_cast<std::size_t>(Operation::AfAreaMarks) + 1U,
        "the new operation follows afAreaMarks and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U &&
        std::ranges::find(kWpdAgentV3Presses, Press::AdjustResult) == kWpdAgentV3Presses.end(), "the adjustment is outside the fixed tables");
    Check(static_cast<std::size_t>(Press::AdjustResult) == kWpdAgentV3Presses.size() + 6U &&
        static_cast<std::size_t>(Press::AdjustResult) == static_cast<std::size_t>(Press::MoveAfAreaJoined) + 1U, "the new press follows the others");
    for (const auto operation : {Operation::Hello, Operation::AfArea, Operation::AfAreaJoined, Operation::AfAreaMarks, Operation::Calibration}) {
        Check(WpdAgentV3SuccessCode(operation) != WpdAgentV3SuccessCode(Operation::ResultAdjust), "the answer has a name of its own");
    }
    Check(kWpdAgentV3ResultAdjustActionNames.size() == 4U && WpdAgentV3ResultAdjustActionName(AdjustAction::Step) == "step" &&
        WpdAgentV3ResultAdjustActionName(AdjustAction::Reset) == "reset" && WpdAgentV3ResultAdjustActionName(AdjustAction::Remake) == "remake" &&
        WpdAgentV3ResultAdjustActionName(AdjustAction::Keep) == "keep" &&
        WpdAgentV3ResultAdjustActionFromName("remake") == AdjustAction::Remake && WpdAgentV3ResultAdjustActionFromName("keep") == AdjustAction::Keep &&
        !WpdAgentV3ResultAdjustActionFromName("Step") && !WpdAgentV3ResultAdjustActionFromName("Keep") &&
        !WpdAgentV3ResultAdjustActionFromName("undo"), "the action names are exact");

    // The press is refused with three of the codes that exist, and with no code of its own.
    const auto own = WpdAgentV3PressCodesOf(Press::AdjustResult);
    Check(own.size() == 3U && own[0] == Code::CaptureRunning && own[1] == Code::SeenSerialChanged && own[2] == Code::CompositeNotReady,
        "the codes of the press are captureRunning, seenSerialChanged and compositeNotReady");

    // A step: read with its fields, written back to the same bytes and kept in the payload of the answer.
    const auto step_request = RecalPressRequest("AdjustResult", id, AdjustFields("step", true));
    const auto parsed = ParseWpdAgentV3Request(step_request, aliases, false, false, false, kAdjustParts);
    Check(parsed.ok, "an AdjustResult step is read");
    if (parsed.ok) {
        const auto& read = parsed.request;
        Check(read.operation == Operation::Press && read.press == Press::AdjustResult && read.press_id == id && read.camera_alias.empty() &&
            read.adjust_action == AdjustAction::Step && read.adjust_run_id == "run-111-1" && read.seen_adjust_serial == 3U &&
            read.direction == WpdAgentV2Direction::Right && read.size == WpdAgentV2StepSize::Fine, "the fields of a step are read");
        Check(BuildWpdAgentV3Request(read) == step_request, "a step round trips to the same bytes");
        const auto payload = WpdAgentV3PressPayloadOf(read);
        Check(payload.press == Press::AdjustResult && payload.adjust_action == AdjustAction::Step && payload.adjust_run_id == "run-111-1" &&
            payload.seen_adjust_serial == 3U && payload.direction == WpdAgentV2Direction::Right && payload.size == WpdAgentV2StepSize::Fine,
            "the payload of the answer repeats the fields");
        const auto answer = BuildWpdAgentV3PressResponse(read.request_id, payload);
        Check(answer.find("\"action\":\"step\",\"runId\":\"run-111-1\",\"seenAdjustSerial\":3,\"direction\":\"right\",\"size\":\"fine\"}") !=
                  std::string::npos && answer.find("cameraAlias") == std::string::npos && answer.find("seenSerial\"") == std::string::npos,
            "the acceptance repeats the press in the order of the document, with no camera");
        const auto expectation = Expect(read, aliases);
        const auto received = ParseWpdAgentV3Response(answer, expectation);
        Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance is read and written back");
        // The client holds the answer to the press it sent: another value is a violation.
        const auto changed = [&](const std::function<void(WpdAgentV3PressPayload&)>& change) {
            auto other = payload;
            change(other);
            return BuildWpdAgentV3PressResponse(read.request_id, other);
        };
        for (const std::string& other : {changed([](auto& p) { p.seen_adjust_serial = 4U; }), changed([](auto& p) { p.adjust_run_id = "run-111-2"; }),
                 changed([](auto& p) { p.adjust_action = AdjustAction::Reset; }), changed([](auto& p) { p.direction = WpdAgentV2Direction::Left; }),
                 changed([](auto& p) { p.size = WpdAgentV2StepSize::Coarse; }), changed([&](auto& p) { p.press_id = PressId(92); })}) {
            Check(!ParseWpdAgentV3Response(other, expectation).ok, "an acceptance that changes a field of the press is refused");
        }
    }

    // A reset, a remake and a keep: no direction and no size.
    for (const auto& [name, action] : {std::pair<std::string_view, AdjustAction>{"reset", AdjustAction::Reset},
             std::pair<std::string_view, AdjustAction>{"remake", AdjustAction::Remake},
             std::pair<std::string_view, AdjustAction>{"keep", AdjustAction::Keep}}) {
        const auto text = RecalPressRequest("AdjustResult", id, AdjustFields(name, false));
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kAdjustParts);
        Check(read.ok && read.request.adjust_action == action && read.request.adjust_run_id == "run-111-1" && read.request.seen_adjust_serial == 3U,
            "the fields of this action are read", name);
        Check(read.ok && BuildWpdAgentV3Request(read.request) == text, "this action round trips to the same bytes", name);
        if (read.ok) {
            const auto answer = BuildWpdAgentV3PressResponse(read.request.request_id, WpdAgentV3PressPayloadOf(read.request));
            Check(answer.find("direction") == std::string::npos && answer.find("\"size\"") == std::string::npos,
                "the acceptance of this action has no direction and no size", name);
            const auto expectation = Expect(read.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance of this action is read and written back", name);
        }
        // The fields of a step are an extra field for this action.
        const auto with_step = ParseWpdAgentV3Request(RecalPressRequest("AdjustResult", id, AdjustFields(name, true)), aliases, false, false, false, kAdjustParts);
        Check(!with_step.ok && with_step.rejection == Rejection::UnexpectedField, "a direction and a size are refused for this action", name);
    }
    const auto step_without = ParseWpdAgentV3Request(RecalPressRequest("AdjustResult", id, AdjustFields("step", false)), aliases, false, false, false, kAdjustParts);
    Check(!step_without.ok && step_without.rejection == Rejection::UnexpectedField, "a step without its direction and size is refused");

    // The refusals of the reader, in the order of the recalibration press: the fields, then the types, then the values.
    const auto refusal = [&](const std::string& text) {
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kAdjustParts);
        return read.ok ? std::optional<Rejection>() : std::optional<Rejection>(read.rejection);
    };
    Check(refusal(RecalPressRequest("AdjustResult", id)) == Rejection::UnexpectedField, "a press without its fields");
    Check(refusal(RecalPressRequest("AdjustResult", id, ",\"runId\":\"run-111-1\",\"seenAdjustSerial\":3,\"direction\":\"right\",\"size\":\"fine\"")) ==
              Rejection::UnexpectedField, "a press without its action");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("undo", false))) == Rejection::UnknownPress, "an action that is not in the table");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("Step", true))) == Rejection::UnknownPress, "an action is spelled exactly");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true) + ",\"amount\":4")) == Rejection::UnexpectedField, "an amount has no place");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("reset", false) + ",\"cameraAlias\":\"CAM-A\"")) == Rejection::UnexpectedField,
        "the press names no camera");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true) + ",\"seenSerial\":1")) == Rejection::UnexpectedField,
        "the serial of the other presses has no place");
    for (const std::string_view run : {"\"latest\"", "\"run-111\"", "\"\"", "7", "null", "\"run-1-2-3\""}) {
        Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("remake", false, run))) == Rejection::InvalidFieldType,
            "a run that is not a run id", run);
    }
    for (const std::string_view serial : {"-1", "2147483648", "1.5", "\"3\"", "null", "true"}) {
        Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("remake", false, "\"run-111-1\"", serial))) == Rejection::InvalidFieldType,
            "a serial that is not a count in range", serial);
    }
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("remake", false, "\"run-111-1\"", "2147483647"))) == std::nullopt, "the largest serial is read");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("remake", false, "\"run-111-1\"", "0"))) == std::nullopt, "a serial of 0 is read");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true, "\"run-111-1\"", "3", "5", "\"fine\""))) == Rejection::InvalidFieldType,
        "a direction that is not a string");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true, "\"run-111-1\"", "3", "\"right\"", "1"))) == Rejection::InvalidFieldType,
        "a size that is not a string");
    for (const std::string& bad : {std::string("short"), std::string(32, 'g'), std::string(33, 'a')}) {
        Check(refusal(RecalPressRequest("AdjustResult", bad, AdjustFields("reset", false))) == Rejection::InvalidPressId, "a press id that is not valid", bad);
    }
    Check(refusal(RecalPressRequest("AdjustResult", "short", AdjustFields("remake", false, "\"latest\""))) == Rejection::InvalidFieldType,
        "the types are judged before the id");
    Check(refusal(RecalPressRequest("AdjustResult", "short", AdjustFields("step", true, "\"run-111-1\"", "3", "\"upward\"", "\"fine\""))) ==
              Rejection::InvalidPressId, "the id is judged before the direction");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true, "\"run-111-1\"", "3", "\"upward\"", "\"medium\""))) ==
              Rejection::UnknownDirection, "a direction that is not in the table, before the size");
    Check(refusal(RecalPressRequest("AdjustResult", id, AdjustFields("step", true, "\"run-111-1\"", "3", "\"right\"", "\"medium\""))) ==
              Rejection::UnknownStepSize, "a size that is not in the table");
    for (const std::string_view direction : {"left", "right", "up", "down", "rotateCcw", "rotateCw"}) {
        for (const std::string_view size : {"fine", "coarse", "pixel"}) {
            const std::string text = RecalPressRequest("AdjustResult", id,
                AdjustFields("step", true, "\"run-111-1\"", "3", "\"" + std::string(direction) + "\"", "\"" + std::string(size) + "\""));
            const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kAdjustParts);
            Check(read.ok && BuildWpdAgentV3Request(read.request) == text, "every direction and size of a step is read and written back", direction);
        }
    }

    // Without the part the press is unknown, whatever its fields; the other parts do not open it.
    for (const auto& text : {step_request, RecalPressRequest("AdjustResult", id, ",\"extra\":1")}) {
        const auto unknown = ParseWpdAgentV3Request(text, aliases);
        Check(!unknown.ok && unknown.rejection == Rejection::UnknownPress, "an Agent without the adjustment does not know the press");
        const auto flags_only = ParseWpdAgentV3Request(text, aliases, true, true, true);
        Check(!flags_only.ok && flags_only.rejection == Rejection::UnknownPress, "the three flags do not open the press");
        for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
                 WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true},
                 WpdAgentV3OptionalParts{.af_area_marks = true}}) {
            const auto wrong = ParseWpdAgentV3Request(text, aliases, false, false, false, other);
            Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "another part does not open the press");
        }
    }

    // The operation takes no field and is opened by its own part only.
    const auto operation = RecalOperationRequest("resultAdjust", "{}");
    const auto read_operation = ParseWpdAgentV3Request(operation, aliases, false, false, false, kAdjustParts);
    Check(read_operation.ok && read_operation.request.operation == Operation::ResultAdjust && BuildWpdAgentV3Request(read_operation.request) == operation,
        "the operation is read and round trips to the same bytes");
    const auto no_part = ParseWpdAgentV3Request(operation, aliases);
    Check(!no_part.ok && no_part.rejection == Rejection::UnsupportedOperation, "an Agent without the adjustment does not know the operation");
    Check(!ParseWpdAgentV3Request(operation, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true}, WpdAgentV3OptionalParts{.af_area_marks = true}}) {
        const auto wrong = ParseWpdAgentV3Request(operation, aliases, false, false, false, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    for (const std::string_view other : {"afArea", "afAreaJoined", "afAreaMarks", "calibration", "oneCameraCapture"}) {
        Check(!ParseWpdAgentV3Request(RecalOperationRequest(other, "{}"), aliases, false, false, false, kAdjustParts).ok,
            "the adjustment does not open another operation", other);
    }
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("resultAdjust", "{\"runId\":\"run-111-1\"}"), aliases, false, false, false, kAdjustParts);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a run selector is refused");

    // The writers refuse a value that the reader would refuse.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::Press;
    built.press = Press::AdjustResult;
    built.press_id = id;
    built.adjust_action = AdjustAction::Step;
    built.adjust_run_id = "run-111-1";
    built.seen_adjust_serial = 3U;
    built.direction = WpdAgentV2Direction::RotateCw;
    built.size = WpdAgentV2StepSize::Coarse;
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete AdjustResult request is written");
    const auto broken = [&](const std::function<void(WpdAgentV3Request&)>& change) {
        auto copy = built;
        change(copy);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); }) &&
               CalThrows([&] { static_cast<void>(BuildWpdAgentV3PressResponse(copy.request_id, WpdAgentV3PressPayloadOf(copy))); });
    };
    Check(broken([](auto& r) { r.adjust_run_id = "latest"; }), "a run that is not a run id is not written");
    Check(broken([](auto& r) { r.adjust_run_id.clear(); }), "an empty run is not written");
    Check(broken([](auto& r) { r.seen_adjust_serial = kWpdAgentV3MaxCounter + 1U; }), "a serial past the limit is not written");
    Check(broken([](auto& r) { r.adjust_action = static_cast<AdjustAction>(9); }), "an action that is not in the table is not written");
    auto short_id = built;
    short_id.press_id = "short";
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(short_id)); }), "a press id of the wrong shape is not written");
    auto reset = built;
    reset.adjust_action = AdjustAction::Reset;
    Check(BuildWpdAgentV3Request(reset) == RecalOperationRequest("press",
        "{\"press\":\"AdjustResult\",\"pressId\":\"" + id + "\"" + AdjustFields("reset", false) + "}", "wd-8001"),
        "a reset is written with no direction and no size");
    auto keep = built;
    keep.adjust_action = AdjustAction::Keep;
    Check(BuildWpdAgentV3Request(keep) == RecalOperationRequest("press",
        "{\"press\":\"AdjustResult\",\"pressId\":\"" + id + "\"" + AdjustFields("keep", false) + "}", "wd-8001"),
        "a keep is written with no direction and no size");

    // The ledger: the ids go to the table of the steps, and an id is single-use across the presses.
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::AdjustResult, PressId(1)) == Outcome::Fresh && ledger.StepSize() == 1U && ledger.ControlSize() == 0U &&
        ledger.FocusSize() == 0U && ledger.SettingsSize() == 0U, "an AdjustResult press id goes to the step table");
    Check(ledger.Remember(Press::StepPosition, PressId(1)) == Outcome::AlreadySeen && ledger.Remember(Press::AdjustResult, PressId(1)) == Outcome::AlreadySeen,
        "an id is single-use across the presses");
    Check(ledger.Remember(Press::StartLive, PressId(2)) == Outcome::Fresh && ledger.Remember(Press::AdjustResult, PressId(2)) == Outcome::AlreadySeen,
        "an id of the control table is not reused");
    for (std::uint32_t i = 0; ledger.StepSize() < kWpdAgentV3StepLedgerCapacity; ++i) {
        if (ledger.Remember(Press::AdjustResult, PressId(1000U + i)) != Outcome::Fresh) break;
    }
    Check(ledger.StepSize() == kWpdAgentV3StepLedgerCapacity && ledger.Remember(Press::AdjustResult, PressId(0x400000U)) == Outcome::TableFull &&
        ledger.Remember(Press::StepPosition, PressId(0x400001U)) == Outcome::TableFull, "a full step table refuses both presses");
    Check(ledger.Remember(Press::StartLive, PressId(0x400002U)) == Outcome::Fresh, "a full step table leaves the control table alone");

    // The judgement: a refusal is one of the three codes, and another code is a failure that is never sent.
    WpdAgentV3PressLedger fresh;
    auto judged = built;
    const auto taken = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted AdjustResult press is remembered");
    for (const auto code : own) {
        judged.press_id = PressId(100U + static_cast<std::uint32_t>(code));
        const auto refused = WpdAgentV3JudgePress(judged, fresh, aliases, [&] { return std::optional<Code>(code); });
        Check(refused.rejection == Rejection::PressNotAllowed && refused.code == code, "a code of the press is sent", WpdAgentV3PressCodeName(code));
        const auto bytes = BuildWpdAgentV3PressAnswer(judged, refused);
        Check(ParseWpdAgentV3Response(bytes, Expect(judged, aliases)).ok, "the refusal with a code of the press is read", WpdAgentV3PressCodeName(code));
    }
    judged.press_id = PressId(63);
    const auto wrong = WpdAgentV3JudgePress(judged, fresh, aliases, [] { return std::optional<Code>(Code::CameraHold); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code that is not of the press is not sent");
    const auto reuse = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(reuse.rejection == Rejection::PressAlreadySeen, "the id of a taken press is refused");

    // The refusals the client reads for the press: the common ones and the two of a step; a refusal for a camera is refused.
    const auto expectation = Expect(built, aliases);
    for (const auto code : {Rejection::UnexpectedField, Rejection::InvalidFieldType, Rejection::UnknownPress, Rejection::InvalidPressId,
             Rejection::UnknownDirection, Rejection::UnknownStepSize, Rejection::PressAlreadySeen, Rejection::AgentFailure}) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok, "a refusal of the press is read", WpdAgentV3RejectionCode(code));
    }
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnknownCameraAlias, "wd-8001"), expectation).ok,
        "the press names no camera, so a refusal for a camera is refused");
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::LiveViewFrameUnavailable, "wd-8001"), expectation).ok,
        "a refusal of a frame is refused");
    const auto operation_expectation = Expectation::ForResultAdjust("wd-8001");
    Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnsupportedOperation, "wd-8001"), operation_expectation).ok,
        "an Agent without the adjustment is read");
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnknownDirection, "wd-8001"), operation_expectation).ok &&
        !ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(Rejection::UnknownPress, "wd-8001"), operation_expectation).ok,
        "the operation has no direction and no press to refuse");
}

// The answer to `resultAdjust` the way the Agent makes it for a result that can be adjusted.
WpdAgentV3ResultAdjust AdjustAnswer() {
    WpdAgentV3ResultAdjust answer;
    answer.run_id = "run-111-1";
    answer.revision = 1U;
    answer.available = true;
    answer.status = WpdAgentV3ResultAdjustStatus::Idle;
    answer.adjust_serial = 3U;
    answer.entered = "手直し: 左右 右へ 4 px・上下 0 px・回り 0°";
    answer.rows = {result_adjust_text::HeadingText(), result_adjust_text::OnlyThisSheetText()};
    answer.allowed = WpdAgentV3ResultAdjustAllowed{true, true, true};
    return answer;
}

bool AdjustWriterRefuses(const WpdAgentV3ResultAdjust& answer) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultAdjustResponse("wd-8501", answer)); });
}

void CheckResultAdjustAnswer(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    // The sample of an answer that offers the adjustment is the bytes the writer makes, with the sentences the Agent makes.
    const auto answer = AdjustAnswer();
    Check(CheckWpdAgentV3ResultAdjust(answer) == nullptr, "the answer of the Agent keeps the rules");
    const auto bytes = BuildWpdAgentV3ResultAdjustResponse("wd-8501", answer);
    Check(bytes == Compact(ReadFile(fixtures / "result-adjust-idle.response.json")), "the writer makes the bytes of the sample");
    Check(bytes.find("\"payload\":{\"runId\":\"run-111-1\",\"revision\":1,\"available\":true,\"status\":\"idle\",\"adjustSerial\":3,\"entered\":") != std::string::npos &&
        bytes.find("\"allowed\":{\"step\":true,\"reset\":true,\"remake\":true,\"keep\":false}}}") != std::string::npos,
        "the eight fields are written in the order of the document");
    const auto expectation = Expectation::ForResultAdjust("wd-8501");
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "ResultAdjust" &&
        std::get_if<WpdAgentV3ResultAdjust>(&read.response.payload) != nullptr && *std::get_if<WpdAgentV3ResultAdjust>(&read.response.payload) == answer,
        "the answer is read back as it was written");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaMarks("wd-8501", aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaJoined("wd-8501", aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForResultAdjust("wd-8502")).ok, "the answer is not the answer of another operation or request");

    // The sentences of the sample are the ones of result_adjust_text.
    const auto row_of = [&](const char* file, std::size_t index) {
        const auto root = Parse(ReadFile(fixtures / file));
        return root.object.at("payload").object.at("rows").array.at(index).string;
    };
    Check(row_of("result-adjust-idle.response.json", 0) == result_adjust_text::HeadingText(), "the heading of the sample is the sentence of the function");
    Check(row_of("result-adjust-idle.response.json", 1) == result_adjust_text::OnlyThisSheetText(), "the scope row of the sample is the sentence of the function");
    Check(row_of("result-adjust-checking.response.json", 1) == result_adjust_text::OnlyThisSheetText(), "the scope row stands right after the heading while a step is checked");
    Check(row_of("result-adjust-checking.response.json", 2) == result_adjust_text::CheckingText(), "the checking row of the sample is the sentence of the function");
    Check(row_of("result-adjust-not-offered.response.json", 0) == result_adjust_text::NotOfferedText(), "the row of a result that is not offered");
    Check(row_of("result-adjust-condition-changed.response.json", 0) == result_adjust_text::ConditionChangedText(), "the row of a changed condition");
    Check(row_of("result-adjust-remaking.response.json", 2) == result_adjust_text::RemakingText(3U), "the row of a remake that runs");
    Check(row_of("result-adjust-failed.response.json", 2) == result_adjust_text::RemakeFailedText(result_adjust_text::RemakeFailure::composite_unavailable),
        "the row of a remake that failed");

    // An answer of an Agent that can keep the position (#471): the fourth button, and the second row that names it.
    auto offered_keep = answer;
    offered_keep.rows = {result_adjust_text::HeadingText(), result_adjust_text::OnlyThisSheetText(true)};
    offered_keep.allowed.keep = true;
    const auto keep_bytes = BuildWpdAgentV3ResultAdjustResponse("wd-8501", offered_keep);
    Check(keep_bytes == Compact(ReadFile(fixtures / "result-adjust-keep-offered.response.json")), "the writer makes the bytes of the sample with the keep");
    const auto keep_read = ParseWpdAgentV3Response(keep_bytes, expectation);
    const auto* keep_answer = std::get_if<WpdAgentV3ResultAdjust>(&keep_read.response.payload);
    Check(keep_read.ok && keep_answer != nullptr && keep_answer->allowed.keep && *keep_answer == offered_keep, "the keep is read back as it was written");

    // The rules that the answer decides alone: the writer refuses what the check refuses.
    const auto refuses = [&](const std::function<void(WpdAgentV3ResultAdjust&)>& change) {
        auto copy = answer;
        change(copy);
        const bool writer = AdjustWriterRefuses(copy);
        const bool check = CheckWpdAgentV3ResultAdjust(copy) != nullptr;
        return writer && check;
    };
    const auto accepts = [&](const std::function<void(WpdAgentV3ResultAdjust&)>& change) {
        auto copy = answer;
        change(copy);
        const bool writer = AdjustWriterRefuses(copy);
        const bool check = CheckWpdAgentV3ResultAdjust(copy) != nullptr;
        return !writer && !check;
    };
    Check(!AdjustWriterRefuses(answer), "an answer that keeps the rules is written");
    Check(refuses([](auto& a) { a.revision.reset(); }), "a run without a version");
    Check(refuses([](auto& a) { a.run_id.reset(); }), "a version without a run");
    Check(refuses([](auto& a) { a.run_id = "latest"; }), "a run that is not a run id");
    Check(refuses([](auto& a) { a.revision = 0U; }), "a version of 0");
    Check(refuses([](auto& a) { a.revision = kWpdAgentV3MaxResultRevision + 1U; }), "a version past the limit");
    Check(accepts([](auto& a) { a.revision = kWpdAgentV3MaxResultRevision; }), "the largest version");
    Check(refuses([](auto& a) { a.adjust_serial = kWpdAgentV3MaxCounter + 1U; }), "a serial past the limit");
    Check(accepts([](auto& a) { a.adjust_serial = kWpdAgentV3MaxCounter; }), "the largest serial");
    Check(refuses([](auto& a) { a.status = static_cast<WpdAgentV3ResultAdjustStatus>(9); }), "a status that is not in the table");
    Check(refuses([](auto& a) { a.status = WpdAgentV3ResultAdjustStatus::Remaking; }), "a button is allowed while the composite is made again");
    Check(accepts([](auto& a) { a.status = WpdAgentV3ResultAdjustStatus::Remaking; a.allowed = {}; }), "a remake that runs allows nothing");
    Check(refuses([](auto& a) { a.status = WpdAgentV3ResultAdjustStatus::Remaking; a.allowed = {}; a.allowed.keep = true; }),
        "the keep is allowed while the composite is made again");
    Check(refuses([](auto& a) { a.available = false; a.entered.clear(); a.allowed = {}; a.allowed.keep = true; }),
        "an answer that is not available but allows the keep");
    Check(accepts([](auto& a) { a.status = WpdAgentV3ResultAdjustStatus::Failed; }), "a remake that failed allows the buttons");
    Check(refuses([](auto& a) { a.available = false; }), "an answer that is not available but allows buttons");
    Check(accepts([](auto& a) { a.available = false; a.entered.clear(); a.allowed = {}; }), "an answer that is not available says nothing of an amount");
    Check(refuses([](auto& a) { a.available = false; a.entered.clear(); a.allowed = {}; a.status = WpdAgentV3ResultAdjustStatus::Failed; }),
        "an answer that is not available is idle");
    Check(refuses([](auto& a) { a.available = false; a.allowed = {}; }), "an answer that is not available enters nothing");
    Check(refuses([](auto& a) { a.run_id.reset(); a.revision.reset(); }), "an answer without a result offers nothing");
    Check(accepts([](auto& a) { a.run_id.reset(); a.revision.reset(); a.available = false; a.entered.clear(); a.rows.clear(); a.allowed = {}; }),
        "an answer without a result that says nothing");
    Check(refuses([](auto& a) { a.run_id.reset(); a.revision.reset(); a.available = false; a.entered.clear(); a.allowed = {}; }),
        "an answer without a result has no row");
    Check(refuses([](auto& a) { a.rows.assign(kWpdAgentV3MaxRows + 1U, "x"); }), "more rows than the limit");
    Check(accepts([](auto& a) { a.rows.assign(kWpdAgentV3MaxRows, "x"); }), "as many rows as the limit");
    Check(refuses([](auto& a) { a.rows = {std::string(kWpdAgentMaxTextBytes + 1U, 'x')}; }), "a row longer than the limit");
    Check(refuses([](auto& a) { a.rows = {std::string()}; }), "an empty row");
    Check(refuses([](auto& a) { a.rows = {"line\nbreak"}; }), "a row with a control character");
    Check(refuses([](auto& a) { a.entered = std::string(kWpdAgentMaxTextBytes + 1U, 'x'); }), "an entered amount longer than the limit");
    Check(refuses([](auto& a) { a.entered = "line\nbreak"; }), "an entered amount with a control character");
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultAdjustResponse("wd-0001", answer)); }), "the request id of the answer is a request id");
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultAdjustResponse("bad id", answer)); }), "a request id of the wrong shape is not written");

    // The reader: the eight fields only, each of its type and range, and the same rules as the writer.
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "an extra field of the answer",
        [](JsonValue& root) { At(root, {"payload"}).object["extra"] = Value(JsonKind::number, "1"); });
    for (const char* field : {"runId", "revision", "available", "status", "adjustSerial", "entered", "rows", "allowed"}) {
        CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, field,
            [field](JsonValue& root) { At(root, {"payload"}).object.erase(field); });
    }
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "an extra button",
        [](JsonValue& root) { At(root, {"payload", "allowed"}).object["undo"] = Value(JsonKind::boolean, {}, true); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a missing button",
        [](JsonValue& root) { At(root, {"payload", "allowed"}).object.erase("remake"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "the three buttons without the keep",
        [](JsonValue& root) { At(root, {"payload", "allowed"}).object.erase("keep"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a keep that is not a flag",
        [](JsonValue& root) { At(root, {"payload", "allowed", "keep"}) = Value(JsonKind::string, "true"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a button that is not a flag",
        [](JsonValue& root) { At(root, {"payload", "allowed", "step"}) = Value(JsonKind::string, "true"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a status that is not in the table",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "paused"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a status spelled in capitals",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "Idle"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a negative serial",
        [](JsonValue& root) { At(root, {"payload", "adjustSerial"}) = Value(JsonKind::number, "-1"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a serial past the limit",
        [](JsonValue& root) { At(root, {"payload", "adjustSerial"}) = Value(JsonKind::number, "2147483648"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a serial that is not whole",
        [](JsonValue& root) { At(root, {"payload", "adjustSerial"}) = Value(JsonKind::number, "1.5"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a version of 0",
        [](JsonValue& root) { At(root, {"payload", "revision"}) = Value(JsonKind::number, "0"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a version past the limit",
        [](JsonValue& root) { At(root, {"payload", "revision"}) = Value(JsonKind::number, "1000"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a version that is a string",
        [](JsonValue& root) { At(root, {"payload", "revision"}) = Value(JsonKind::string, "1"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a version without a run",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::null_value); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a run that is not a run id",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "latest"); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a run that is a number",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::number, "7"); });
    CheckMutation(fixtures, "result-adjust-no-result.response.json", expectation, "a run without a version",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "run-111-1"); });
    CheckMutation(fixtures, "result-adjust-no-result.response.json", expectation, "a result that is not there but a button is allowed",
        [](JsonValue& root) { At(root, {"payload", "allowed", "step"}) = Value(JsonKind::boolean, {}, true); });
    CheckMutation(fixtures, "result-adjust-no-result.response.json", expectation, "a result that is not there but a row is said",
        [](JsonValue& root) { At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::string, "text")); });
    CheckMutation(fixtures, "result-adjust-not-offered.response.json", expectation, "an adjustment that is not offered but a button is allowed",
        [](JsonValue& root) { At(root, {"payload", "allowed", "remake"}) = Value(JsonKind::boolean, {}, true); });
    CheckMutation(fixtures, "result-adjust-not-offered.response.json", expectation, "an adjustment that is not offered but is at work",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "remaking"); });
    CheckMutation(fixtures, "result-adjust-remaking.response.json", expectation, "a button that is allowed while the composite is made again",
        [](JsonValue& root) { At(root, {"payload", "allowed", "reset"}) = Value(JsonKind::boolean, {}, true); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "a row that is not a string",
        [](JsonValue& root) { At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::number, "1")); });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "more rows than the limit",
        [](JsonValue& root) {
            for (std::size_t index = 0; index <= kWpdAgentV3MaxRows; ++index) At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::string, "x"));
        });
    CheckMutation(fixtures, "result-adjust-idle.response.json", expectation, "an entered amount that is not a string",
        [](JsonValue& root) { At(root, {"payload", "entered"}) = Value(JsonKind::null_value); });
    for (const char* file : {"result-adjust-idle.response.json", "result-adjust-checking.response.json", "result-adjust-remaking.response.json",
             "result-adjust-failed.response.json", "result-adjust-not-offered.response.json", "result-adjust-condition-changed.response.json",
             "result-adjust-no-result.response.json", "result-adjust-revision.response.json"}) {
        const auto sample = ParseWpdAgentV3Response(ReadFile(fixtures / file), expectation);
        Check(sample.ok, file, sample.violation);
        const auto* payload = sample.ok ? std::get_if<WpdAgentV3ResultAdjust>(&sample.response.payload) : nullptr;
        Check(payload != nullptr && !AdjustWriterRefuses(*payload) &&
            BuildWpdAgentV3ResultAdjustResponse("wd-8501", *payload) == Compact(ReadFile(fixtures / file)), file, "the sample round trips to the same bytes");
    }
}

void CheckResultRevision(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto state_request = ParseWpdAgentV3Request(ReadFile(fixtures / "state.request.json"), aliases);
    Check(state_request.ok, "the state request is read");
    if (!state_request.ok) return;
    const auto state = Expect(state_request.request, aliases);
    const auto request_id = state_request.request.request_id;
    const char* sample = "state-capture-composite-revision.response.json";

    const auto text = ReadFile(fixtures / sample);
    const auto read = ParseWpdAgentV3Response(text, state);
    Check(read.ok, sample, read.violation);
    if (!read.ok) return;
    Check(Rewrite(read.response, state, aliases) == Compact(text), sample, "byte round trip");
    const auto* payload = std::get_if<WpdAgentV3StatePayload>(&read.response.payload);
    Check(payload != nullptr && payload->capture.result.has_value(), sample, "the state holds a result");
    if (payload == nullptr || !payload->capture.result) return;
    const auto& result = *payload->capture.result;
    Check(result.revision == 2U && result.kind == WpdAgentV3ResultKind::Composite && !result.one_camera.has_value(), sample, "a composite with a version");
    Check(std::ranges::any_of(result.rows, [](const auto& row) { return row.kind == "revision"; }), sample, "the row of the kind revision is read");

    // A result without a version is written as it always was, and the version is the last field of all.
    const auto without = [&] {
        auto copy = *payload;
        copy.capture.result->revision.reset();
        return BuildWpdAgentV3StateResponse(request_id, copy, aliases);
    }();
    Check(without.find(",\"revision\":") == std::string::npos, sample, "a result without a version has no field");
    const auto with = BuildWpdAgentV3StateResponse(request_id, *payload, aliases);
    Check(with.find(",\"seamColumn\":16,\"revision\":2}") != std::string::npos, sample, "the version is the last field of the result");
    const auto plain = ParseWpdAgentV3Response(without, state);
    Check(plain.ok, sample, "a result without a version is read: " + plain.violation);

    // The writer refuses what the reader refuses.
    const auto writer_refuses = [&](const std::function<void(WpdAgentV3Result&)>& change) {
        auto copy = *payload;
        change(*copy.capture.result);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3StateResponse(request_id, copy, aliases)); });
    };
    Check(!writer_refuses([](auto&) {}), sample, "the unchanged result is written");
    Check(writer_refuses([](auto& r) { r.revision = 1U; }), sample, "the writer refuses a version of 1");
    Check(writer_refuses([](auto& r) { r.revision = 0U; }), sample, "the writer refuses a version of 0");
    Check(writer_refuses([](auto& r) { r.revision = kWpdAgentV3MaxResultRevision + 1U; }), sample, "the writer refuses a version past the limit");
    Check(!writer_refuses([](auto& r) { r.revision = kWpdAgentV3MaxResultRevision; }), sample, "the writer writes the largest version");
    Check(writer_refuses([](auto& r) { r.one_camera = "CAM-A"; }), sample, "the writer refuses a version with a result of one camera");
    Check(writer_refuses([](auto& r) { r.kind = WpdAgentV3ResultKind::OriginalsOnly; }), sample, "the writer refuses a version without a composite");

    // The reader: the field is there only with a composite, 2 to 999, and not with the field of one camera.
    CheckMutation(fixtures, sample, state, "a version of 1",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::number, "1"); });
    CheckMutation(fixtures, sample, state, "a version of 0",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::number, "0"); });
    CheckMutation(fixtures, sample, state, "a version past the limit",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::number, "1000"); });
    CheckMutation(fixtures, sample, state, "a version that is a string",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::string, "2"); });
    CheckMutation(fixtures, sample, state, "a version that is not whole",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::number, "2.5"); });
    CheckMutation(fixtures, sample, state, "a version that is null",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "revision"}) = Value(JsonKind::null_value); });
    CheckMutation(fixtures, sample, state, "a version with the field of one camera",
        [](JsonValue& root) { At(root, {"payload", "capture", "result"}).object["oneCamera"] = Value(JsonKind::string, "CAM-A"); });
    CheckMutation(fixtures, sample, state, "a version of a result that is not a composite",
        [](JsonValue& root) { At(root, {"payload", "capture", "result", "kind"}) = Value(JsonKind::string, "originalsOnly"); });
    CheckMutation(fixtures, sample, state, "another field beside the version",
        [](JsonValue& root) { At(root, {"payload", "capture", "result"}).object["revisions"] = Value(JsonKind::number, "2"); });

    // The result of the state before keeps its nine fields: no version, no change.
    const auto old_text = ReadFile(fixtures / "state-capture-composite.response.json");
    const auto old_read = ParseWpdAgentV3Response(old_text, state);
    Check(old_read.ok, "state-capture-composite.response.json", old_read.violation);
    const auto* old_payload = old_read.ok ? std::get_if<WpdAgentV3StatePayload>(&old_read.response.payload) : nullptr;
    Check(old_payload != nullptr && old_payload->capture.result.has_value() && !old_payload->capture.result->revision.has_value(),
        "state-capture-composite.response.json", "a result of version 1 has no version field");
}

// The samples of the section `resultAdjust` of the index (#445): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckResultAdjustSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("resultAdjust").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::ResultAdjust) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::ResultAdjust) &&
        section.at("press").string == WpdAgentV3PressName(Press::AdjustResult), "resultAdjust index names");
    std::vector<std::string_view> own_codes;
    for (const auto code : WpdAgentV3PressCodesOf(Press::AdjustResult)) own_codes.push_back(WpdAgentV3PressCodeName(code));
    Check(std::ranges::equal(Strings(section.at("pressNotAllowedCodes")), own_codes), "resultAdjust index codes");
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "resultAdjust index limit", key);
    };
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxRevision", kWpdAgentV3MaxResultRevision);
    limit("maxRows", kWpdAgentV3MaxRows);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the part.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the adjustment is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("result-adjust", 0) != 0U, "the resultAdjust samples are not among the cases", item.object.at("id").string);
        Check(item.object.at("id").string != "state-capture-composite-revision", "the state with a version is not among the cases");
    }
    for (const auto& press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string, "the press table of hello does not hold the adjustment", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("AdjustResult") == std::string::npos && hello.find("resultAdjust") == std::string::npos && hello.find("ResultAdjust") == std::string::npos,
        "hello does not name the adjustment");

    // Every result-adjust file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        for (const char* key : {"request", "response"}) {
            const auto& name = item.object.at(key).string;
            if (name.starts_with("result-adjust")) listed.insert(name);
            Check(fs::exists(fixtures / name), "a listed file is there", name);
        }
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("result-adjust")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the result-adjust files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> codes;
    std::set<std::string> refused_results;
    std::set<std::string> statuses;
    std::set<std::string> actions;
    std::size_t states = 0, answers = 0, read_refusals = 0, press_accepts = 0, press_refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "resultAdjust sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const WpdAgentV3OptionalParts parts{.result_adjust = offered};
            const bool is_press = fields.at("operation").string == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);
            const std::string result_code = fields.at("resultCode").string;

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto stand_in = WpdAgentV3PressPayload{.press = Press::AdjustResult, .press_id = PressId(1)};
                const auto expectation = is_press ? Expectation::ForPress(parsed.request_id, stand_in) : Expectation::ForResultAdjust(parsed.request_id);
                const auto received = ParseWpdAgentV3Response(answer, expectation);
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                (is_press ? press_refusals : read_refusals) += 1;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind != "refuse" || result_code == "PressNotAllowed" || result_code == "PressAlreadySeen", id,
                "a refused request that is read is refused by the session or the ledger");
            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);

            if (!is_press) {
                Check(kind == "accept" && received.ok, id, received.violation);
                if (!received.ok) continue;
                Check(received.response.success && received.response.result_code == result_code, id, "response code");
                Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
                if (parsed.request.operation == Operation::State) {
                    ++states;
                    continue;
                }
                ++answers;
                const auto* adjust = std::get_if<WpdAgentV3ResultAdjust>(&received.response.payload);
                Check(adjust != nullptr && CheckWpdAgentV3ResultAdjust(*adjust) == nullptr, id, "the answer passes the check");
                if (adjust != nullptr) statuses.insert(std::string(WpdAgentV3ResultAdjustStatusName(adjust->status)));
                Check(!ParseWpdAgentV3Response(answer, Expectation::ForAfAreaMarks(parsed.request.request_id, aliases)).ok &&
                    !ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id,
                    "the answer is not the answer of another operation");
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::AdjustResult, id, "the press is the adjustment");
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(received.response.success && result_code == "PressAccepted" && repeated != nullptr &&
                    repeated->press == parsed.request.press && repeated->press_id == parsed.request.press_id, id, "the acceptance repeats the press");
                if (repeated != nullptr) {
                    Check(repeated->adjust_action == parsed.request.adjust_action && repeated->adjust_run_id == parsed.request.adjust_run_id &&
                        repeated->seen_adjust_serial == parsed.request.seen_adjust_serial && repeated->camera_alias.empty(), id,
                        "the acceptance repeats the action, the run and the serial");
                    actions.insert(std::string(WpdAgentV3ResultAdjustActionName(repeated->adjust_action)));
                }
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            const auto code = fields.find("code");
            const std::optional<Code> session_refusal = code == fields.end() ? std::nullopt : WpdAgentV3PressCodeFromName(code->second.string);
            Check(code == fields.end() || session_refusal.has_value(), id, "the code of the sample is a code");
            Check(JudgeRecalibration(parsed.request, ledger, aliases, session_refusal, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code, id, "the refusal is read");
            if (code != fields.end()) {
                Check(result_code == "PressNotAllowed", id, "only PressNotAllowed has a code");
                const auto* payload = std::get_if<WpdAgentV3RefusalPayload>(&received.response.payload);
                Check(payload != nullptr && payload->code == session_refusal, id, "the code is read");
                codes.insert(code->second.string);
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 1U && answers == 9U && read_refusals == 2U && press_accepts == 5U && press_refusals == 12U, "resultAdjust sample counts",
        std::to_string(states) + "/" + std::to_string(answers) + "/" + std::to_string(read_refusals) + "/" + std::to_string(press_accepts) + "/" +
        std::to_string(press_refusals));
    Check(codes.size() == own_codes.size(), "every code of the press has a refusal");
    Check(statuses == std::set<std::string>{"idle", "remaking", "failed"}, "every status has a sample");
    Check(actions == std::set<std::string>{"step", "reset", "remake", "keep"}, "every action has a sample");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "UnknownDirection", "UnknownStepSize",
             "PressNotAllowed", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

// ---------------------------------------------------------------------------
// The press that tells the Agent that a result was put away (optional, #449): the press `DismissResult` and the row kind `liveHeld`
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kDismissParts{.result_dismiss = true};

// The field of a DismissResult press after its id, as text so that a test can break one.
std::string DismissFields(std::string_view run = "\"run-111-1\"") { return ",\"runId\":" + std::string(run); }

void CheckResultDismissPress(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV3PressLedger::Outcome;
    const std::string id = PressId(93);

    // The names and the tables: the press is outside the fixed tables, which keep their size, and it follows the other presses.
    Check(WpdAgentV3PressName(Press::DismissResult) == "DismissResult" && kWpdAgentV3DismissResultPressName == "DismissResult" &&
        WpdAgentV3PressFromName("DismissResult") == Press::DismissResult && !WpdAgentV3PressFromName("dismissResult") &&
        !WpdAgentV3PressFromName("ResultDismiss"), "the press name is exact");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U &&
        std::ranges::find(kWpdAgentV3Presses, Press::DismissResult) == kWpdAgentV3Presses.end(), "the press is outside the fixed tables");
    Check(static_cast<std::size_t>(Press::DismissResult) == kWpdAgentV3Presses.size() + 7U &&
        static_cast<std::size_t>(Press::DismissResult) == static_cast<std::size_t>(Press::AdjustResult) + 1U, "the new press follows the others");
    Check(WpdAgentV3PressCodesOf(Press::DismissResult).empty(), "the press has no refusal code of its own");

    // A press: read with its run, written back to the same bytes, and repeated by the acceptance in the order press, pressId, runId.
    const auto request = RecalPressRequest("DismissResult", id, DismissFields());
    const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, kDismissParts);
    Check(parsed.ok, "a DismissResult press is read");
    if (parsed.ok) {
        const auto& read = parsed.request;
        Check(read.operation == Operation::Press && read.press == Press::DismissResult && read.press_id == id && read.camera_alias.empty() &&
            read.dismiss_run_id == "run-111-1", "the fields of the press are read");
        Check(BuildWpdAgentV3Request(read) == request, "the press round trips to the same bytes");
        const auto payload = WpdAgentV3PressPayloadOf(read);
        Check(payload.press == Press::DismissResult && payload.press_id == id && payload.dismiss_run_id == "run-111-1",
            "the payload of the answer repeats the fields");
        const auto answer = BuildWpdAgentV3PressResponse(read.request_id, payload);
        Check(answer.find("\"press\":\"DismissResult\",\"pressId\":\"" + id + "\",\"runId\":\"run-111-1\"}") != std::string::npos &&
                  answer.find("action") == std::string::npos && answer.find("cameraAlias") == std::string::npos,
            "the acceptance repeats the press, the press id and the run, in this order");
        const auto expectation = Expect(read, aliases);
        const auto received = ParseWpdAgentV3Response(answer, expectation);
        Check(received.ok && Rewrite(received.response, expectation, aliases) == answer, "the acceptance is read and written back");
        // The client holds the answer to the press it sent: another run or another id is a violation.
        auto other_run = payload;
        other_run.dismiss_run_id = "run-111-2";
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3PressResponse(read.request_id, other_run), expectation).ok,
            "an acceptance that changes the run is refused");
        auto other_id = payload;
        other_id.press_id = PressId(94);
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3PressResponse(read.request_id, other_id), expectation).ok,
            "an acceptance that changes the press id is refused");
    }

    // The refusals of the reader, in the order of the other presses: the fields, then the types, then the values.
    const auto refusal = [&](const std::string& text) {
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kDismissParts);
        return read.ok ? std::optional<Rejection>() : std::optional<Rejection>(read.rejection);
    };
    Check(refusal(RecalPressRequest("DismissResult", id)) == Rejection::UnexpectedField, "a press without its run");
    Check(refusal(RecalPressRequest("DismissResult", id, DismissFields() + ",\"action\":\"remake\"")) == Rejection::UnexpectedField, "an action has no place");
    Check(refusal(RecalPressRequest("DismissResult", id, DismissFields() + ",\"cameraAlias\":\"CAM-A\"")) == Rejection::UnexpectedField, "the press names no camera");
    Check(refusal(RecalPressRequest("DismissResult", id, DismissFields() + ",\"seenSerial\":1")) == Rejection::UnexpectedField, "a serial has no place");
    Check(refusal(RecalPressRequest("DismissResult", id, ",\"run\":\"run-111-1\"")) == Rejection::UnexpectedField, "the run has one name");
    for (const std::string_view run : {"\"latest\"", "\"run-111\"", "\"\"", "7", "null", "\"run-1-2-3\"", "true"}) {
        Check(refusal(RecalPressRequest("DismissResult", id, DismissFields(run))) == Rejection::InvalidFieldType, "a run that is not a run id", run);
    }
    Check(refusal(RecalPressRequest("DismissResult", id, DismissFields("\"run-111-1\""))) == std::nullopt, "a run id is read");
    for (const std::string& bad : {std::string("short"), std::string(32, 'g'), std::string(33, 'a')}) {
        Check(refusal(RecalPressRequest("DismissResult", bad, DismissFields())) == Rejection::InvalidPressId, "a press id that is not valid", bad);
    }
    Check(refusal(RecalPressRequest("DismissResult", "short", DismissFields("\"latest\""))) == Rejection::InvalidFieldType, "the types are judged before the id");

    // Without the part the press is unknown, whatever its fields; no other part opens it.
    for (const auto& text : {request, RecalPressRequest("DismissResult", id, ",\"extra\":1")}) {
        const auto unknown = ParseWpdAgentV3Request(text, aliases);
        Check(!unknown.ok && unknown.rejection == Rejection::UnknownPress, "an Agent without the part does not know the press");
        const auto flags_only = ParseWpdAgentV3Request(text, aliases, true, true, true);
        Check(!flags_only.ok && flags_only.rejection == Rejection::UnknownPress, "the three flags do not open the press");
        for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
                 WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true},
                 WpdAgentV3OptionalParts{.af_area_marks = true}, WpdAgentV3OptionalParts{.result_adjust = true},
                 WpdAgentV3OptionalParts{.result_preview = true}}) {
            const auto wrong = ParseWpdAgentV3Request(text, aliases, false, false, false, other);
            Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "another part does not open the press");
        }
    }
    // The part opens no other press and no operation.
    Check(!ParseWpdAgentV3Request(RecalPressRequest("AdjustResult", id, AdjustFields("reset", false)), aliases, false, false, false, kDismissParts).ok,
        "the part does not open the adjustment");
    Check(!ParseWpdAgentV3Request(RecalOperationRequest("resultAdjust", "{}"), aliases, false, false, false, kDismissParts).ok &&
        !ParseWpdAgentV3Request(RecalOperationRequest("resultPreview", "{\"slot\":null,\"previewSerial\":0}"), aliases, false, false, false, kDismissParts).ok,
        "the part opens no operation");

    // The writers refuse a value that the reader would refuse.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::Press;
    built.press = Press::DismissResult;
    built.press_id = id;
    built.dismiss_run_id = "run-111-1";
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete DismissResult request is written");
    for (const std::string_view bad : {"latest", "", "run-111", "run-1-2-3"}) {
        auto copy = built;
        copy.dismiss_run_id = std::string(bad);
        Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); }) &&
                  CalThrows([&] { static_cast<void>(BuildWpdAgentV3PressResponse(copy.request_id, WpdAgentV3PressPayloadOf(copy))); }),
            "a run that is not a run id is not written", bad);
    }
    auto short_id = built;
    short_id.press_id = "short";
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(short_id)); }), "a press id of the wrong shape is not written");

    // The ledger: the ids go to the control table, and an id is single-use across the presses.
    WpdAgentV3PressLedger ledger;
    Check(ledger.Remember(Press::DismissResult, PressId(1)) == Outcome::Fresh && ledger.ControlSize() == 1U && ledger.StepSize() == 0U &&
        ledger.FocusSize() == 0U && ledger.SettingsSize() == 0U, "a DismissResult press id goes to the control table");
    Check(ledger.Remember(Press::StartLive, PressId(1)) == Outcome::AlreadySeen && ledger.Remember(Press::DismissResult, PressId(1)) == Outcome::AlreadySeen,
        "an id is single-use across the presses");
    Check(ledger.Remember(Press::AdjustResult, PressId(2)) == Outcome::Fresh && ledger.Remember(Press::DismissResult, PressId(2)) == Outcome::AlreadySeen,
        "an id of the step table is not reused");

    // The judgement: the press is always taken (it has no refusal of its own); a code is never sent for it; an id used before is refused.
    WpdAgentV3PressLedger fresh;
    const auto taken = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(!taken.rejection.has_value() && taken.IdRemembered(), "an accepted DismissResult press is remembered");
    auto next = built;
    next.press_id = PressId(95);
    const auto wrong = WpdAgentV3JudgePress(next, fresh, aliases, [] { return std::optional<Code>(Code::CaptureRunning); });
    Check(wrong.rejection == Rejection::AgentFailure && !wrong.code.has_value(), "a code is not sent for this press");
    const auto reuse = WpdAgentV3JudgePress(built, fresh, aliases, [] { return std::optional<Code>(); });
    Check(reuse.rejection == Rejection::PressAlreadySeen, "the id of a taken press is refused");

    // The refusals the client reads: the common ones; never PressNotAllowed, a camera, a direction or a size.
    const auto expectation = Expect(built, aliases);
    for (const auto code : {Rejection::UnexpectedField, Rejection::InvalidFieldType, Rejection::UnknownPress, Rejection::InvalidPressId,
             Rejection::PressAlreadySeen, Rejection::AgentFailure}) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok, "a refusal of the press is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownCameraAlias, Rejection::UnknownDirection, Rejection::UnknownStepSize, Rejection::LiveViewFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok, "a refusal that is not of the press is refused",
            WpdAgentV3RejectionCode(code));
    }
    // PressNotAllowed, with a code of another press, is a refusal the Agent never gives: the sample of the adjustment is not read.
    const auto not_allowed = ReadFile(fixtures / "result-adjust-refuse-capture-running.response.json");
    const auto not_allowed_id = Parse(not_allowed).object.at("requestId").string;
    Check(!ParseWpdAgentV3Response(not_allowed, Expectation::ForPressRefusal(not_allowed_id, Press::DismissResult)).ok,
        "PressNotAllowed is not an answer to this press");

    // The acceptance of the sample: a change of any field is a violation.
    const auto sample_request = ReadFile(fixtures / "dismiss-result-press.request.json");
    const auto sample = ParseWpdAgentV3Request(sample_request, aliases, false, false, false, kDismissParts);
    Check(sample.ok, "the sample press is read");
    if (sample.ok) {
        const auto sample_expectation = Expect(sample.request, aliases);
        const char* file = "dismiss-result-press.response.json";
        CheckMutation(fixtures, file, sample_expectation, "a run that is another run",
            [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "run-111-2"); });
        CheckMutation(fixtures, file, sample_expectation, "a run that is not a run id",
            [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "latest"); });
        CheckMutation(fixtures, file, sample_expectation, "a press id that is another id",
            [](JsonValue& root) { At(root, {"payload", "pressId"}) = Value(JsonKind::string, std::string(32, 'c')); });
        CheckMutation(fixtures, file, sample_expectation, "a press that is another press",
            [](JsonValue& root) { At(root, {"payload", "press"}) = Value(JsonKind::string, "StartLive"); });
        CheckMutation(fixtures, file, sample_expectation, "an extra field",
            [](JsonValue& root) { At(root, {"payload"}).object["action"] = Value(JsonKind::string, "remake"); });
        CheckMutation(fixtures, file, sample_expectation, "a missing run",
            [](JsonValue& root) { At(root, {"payload"}).object.erase("runId"); });
    }
}

// The samples of the section `dismissResult` of the index (#449): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckResultDismissSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("dismissResult").object;
    Check(section.at("press").string == WpdAgentV3PressName(Press::DismissResult) && section.at("resultCode").string == "PressAccepted",
        "dismissResult index names");
    Check(section.at("pressNotAllowedCodes").array.empty() && WpdAgentV3PressCodesOf(Press::DismissResult).empty(), "dismissResult index codes");
    Check(section.at("rowKind").string == capture_stage_text::kLiveHeldRowKind, "dismissResult index row kind");
    const auto& limits = section.at("limits").object;
    Check(limits.at("maxRows").string == std::to_string(kWpdAgentV3MaxRows) && limits.at("maxTextBytes").string == std::to_string(kWpdAgentMaxTextBytes),
        "dismissResult index limits");

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the press.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the press is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("dismiss-result", 0) != 0U, "the dismissResult samples are not among the cases", item.object.at("id").string);
        Check(item.object.at("id").string != "state-capture-composite-live-held", "the state with a held live is not among the cases");
    }
    for (const auto& press : Strings(index.object.at("presses"))) {
        Check(press != section.at("press").string, "the press table of hello does not hold the press", press);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("DismissResult") == std::string::npos && hello.find("liveHeld") == std::string::npos, "hello does not name the press");

    // Every dismiss-result file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        for (const char* key : {"request", "response"}) {
            const auto& name = item.object.at(key).string;
            if (name.starts_with("dismiss-result")) listed.insert(name);
            Check(fs::exists(fixtures / name), "a listed file is there", name);
        }
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("dismiss-result")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the dismiss-result files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::map<std::string, const JsonValue*> by_id;
    for (const auto& item : section.at("cases").array) by_id[item.object.at("id").string] = &item;

    std::set<std::string> ids;
    std::set<std::string> refused_results;
    std::size_t states = 0, press_accepts = 0, press_refusals = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "dismissResult sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const WpdAgentV3OptionalParts parts{.result_dismiss = offered};
            const bool is_press = fields.at("operation").string == "press";
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);
            const std::string result_code = fields.at("resultCode").string;

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse" && is_press, id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto stand_in = WpdAgentV3PressPayload{.press = Press::DismissResult, .press_id = PressId(1)};
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForPress(parsed.request_id, stand_in));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                ++press_refusals;
                refused_results.insert(result_code);
                continue;
            }

            Check(WpdAgentV3OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");

            if (!is_press) {
                // The state with a held live: the cameras are stopped and the last row of the result is the liveHeld row.
                Check(kind == "accept" && parsed.request.operation == Operation::State && received.response.success &&
                    received.response.result_code == result_code, id, "the state is accepted");
                const auto* state = std::get_if<WpdAgentV3StatePayload>(&received.response.payload);
                Check(state != nullptr && state->capture.result.has_value() && !state->capture.result->rows.empty(), id, "the state has a result with rows");
                if (state != nullptr && state->capture.result && !state->capture.result->rows.empty()) {
                    const auto& rows = state->capture.result->rows;
                    Check(rows.back().kind == capture_stage_text::kLiveHeldRowKind && rows.back().text == capture_stage_text::kLiveHeldRowText, id,
                        "the last row of the result is the liveHeld row, with the sentence of the table");
                    Check(std::ranges::count_if(rows, [](const WpdAgentV3Row& row) { return row.kind == capture_stage_text::kLiveHeldRowKind; }) == 1, id,
                        "the result has one liveHeld row");
                    Check(std::ranges::find(state->capture.result->choices, WpdAgentV3Choice::Retake) != state->capture.result->choices.end(), id,
                        "a result with a liveHeld row offers a retake");
                    Check(IsWpdAgentV3DisplayText(rows.back().text), id, "the liveHeld sentence is a displayed sentence of the pipe");
                    Check(rows.size() <= kWpdAgentV3MaxRows, id, "the rows are within the limit");
                }
                if (state != nullptr) {
                    Check(!state->cameras.empty() && std::ranges::all_of(state->cameras, [](const auto& camera) {
                        return camera.state == WpdAgentCameraState::Stopped; }), id, "the cameras are stopped while the live is held");
                }
                ++states;
                continue;
            }

            // A press: the ledger and the session judge it, and the answer is the Agent's bytes.
            Check(parsed.request.press == Press::DismissResult, id, "the press is the dismiss");
            WpdAgentV3PressLedger ledger;
            bool refused = false;
            if (const auto after = fields.find("after"); after != fields.end()) {
                // A press id that was used: the press before it is judged first, with the same ledger.
                for (const auto& prior_id : after->second.array) {
                    const auto& prior = by_id.at(prior_id.string)->object;
                    const auto prior_request = ParseWpdAgentV3Request(ReadFile(fixtures / prior.at("request").string), aliases, false, false, false, parts);
                    Check(prior_request.ok, id, "the press before is read");
                    bool prior_refused = false;
                    Check(prior_request.ok && JudgeRecalibration(prior_request.request, ledger, aliases, std::nullopt, prior_refused) ==
                        Compact(ReadFile(fixtures / prior.at("response").string)) && !prior_refused, id, "the press before is taken");
                }
            }
            if (kind == "accept") {
                ++press_accepts;
                Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && !refused, id,
                    "the accepted press is judged to the bytes of the sample");
                const auto* repeated = std::get_if<WpdAgentV3PressPayload>(&received.response.payload);
                Check(received.response.success && result_code == "PressAccepted" && repeated != nullptr &&
                    repeated->press == parsed.request.press && repeated->press_id == parsed.request.press_id &&
                    repeated->dismiss_run_id == parsed.request.dismiss_run_id && repeated->camera_alias.empty(), id,
                    "the acceptance repeats the press, the press id and the run");
                continue;
            }
            ++press_refusals;
            refused_results.insert(result_code);
            Check(JudgeRecalibration(parsed.request, ledger, aliases, std::nullopt, refused) == compact_answer && refused, id,
                "the refused press is judged to the bytes of the sample");
            Check(!received.response.success && received.response.result_code == result_code && result_code != "PressNotAllowed", id,
                "the refusal is read and is never PressNotAllowed");
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 1U && press_accepts == 1U && press_refusals == 6U, "dismissResult sample counts",
        std::to_string(states) + "/" + std::to_string(press_accepts) + "/" + std::to_string(press_refusals));
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnknownPress", "InvalidPressId", "PressAlreadySeen"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

// The samples of the section `liveRows` of the index (#453): the states that carry a row about the place of the live picture. The rows
// are copies in the state only (no press, field or table of v3 is theirs), so the samples are not among the cases and the counts stay.
// Every sample is read as the client reads a state and written back as the Agent writes it; then the row of the sample is looked at
// with the kinds and the sentences of capture_stage_text.
// The row of composite.rows that says the scale of a position set by hand (R-1 of #456): the section positionRows has one sample.
void CheckPositionRowSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("positionRows").object;
    Check(Strings(section.at("rowKinds")) == std::vector<std::string>{"livePixelScale"}, "positionRows index row kinds");
    std::set<std::string> case_ids;
    for (const auto& item : index.object.at("cases").array) case_ids.insert(item.object.at("id").string);
    std::size_t states = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(!case_ids.contains(id), "the positionRows sample is not among the cases", id);
            Check(fields.at("response").string == id + ".response.json" && fields.at("rowKind").string == "livePixelScale", id, "the sample is named by its id");
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases);
            Check(parsed.ok && parsed.request.operation == Operation::State, id, "the request is the state request");
            if (!parsed.ok) continue;
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(Rewrite(received.response, expectation, aliases) == Compact(answer), id, "response byte round trip");
            const auto* state = std::get_if<WpdAgentV3StatePayload>(&received.response.payload);
            Check(state != nullptr, id, "the answer is a state");
            if (state == nullptr) continue;
            ++states;
            std::vector<std::string> kinds;
            for (const auto& row : state->composite.rows) kinds.push_back(row.kind);
            Check(kinds == std::vector<std::string>({"unconfirmed", "position", "livePixelScale", "seamVideo", "seamStill"}), id,
                "the row stands after the position row and before the seam rows");
            Check(state->placement.source == WpdAgentV3PlacementSource::Manual, id, "the row is said for a position set by hand");
            const auto row = std::ranges::find_if(state->composite.rows, [](const auto& item) { return item.kind == "livePixelScale"; });
            Check(row != state->composite.rows.end() && row->text.starts_with("ライブの 1 画素は撮影の約 ") && row->text.ends_with(" 画素に当たります。") &&
                    row->text.find("拡大確認") == std::string::npos && row->text.size() <= kWpdAgentMaxTextBytes, id,
                "the row is the first sentence of the preview's scale text alone");
        } catch (const std::exception& error) {
            Check(false, id, std::string("unexpected exception: ") + error.what());
        }
    }
    Check(states == 1U, "positionRows has its one sample");
}

void CheckLiveRowSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    namespace text = capture_stage_text;
    const auto& section = index.object.at("liveRows").object;
    // The row of the Live View that runs with one body of the registered two (#460). The kind and the four sentences of that state are
    // pinned here as the document states them; the sentences are the Agent's, and the row is looked at below with the reader's own types.
    constexpr std::string_view kCameraMissingKind = "cameraMissing";
    constexpr std::string_view kCameraMissingText =
        "登録した 2 台のうち 1 台が見つからなかったので、見つかったカメラだけでライブを映しています。2 台で撮る時は、もう 1 台をつないでから、"
        "ライブを止めて、もう一度始めてください";
    constexpr std::string_view kOneBodyJoinedText = "カメラが 1 台だけなので、つないだ映像は作れません。カメラごとの表示で確かめてください";
    constexpr std::string_view kAbsentBodyText = "このカメラは、ライブを始めた時に見つかりませんでした";
    constexpr std::string_view kTwoBodiesOnlyText = "カメラが 1 台だけなので押せません。1 台で撮る時は、カメラごとの表示のボタンを使ってください";
    const std::vector<std::string_view> kinds{
        text::kLiveStartingRowKind, text::kLiveIdleRowKind, text::kDrawingSwapRowKind, text::kLiveStoppedRowKind, kCameraMissingKind};
    // The Agent's constants are the document's words: a change of one of them is a change of the lines above.
    Check(text::kCameraMissingRowKind == kCameraMissingKind && text::kCameraMissingRowText == kCameraMissingText &&
            text::kOneCameraCompositeStatusText == kOneBodyJoinedText && text::kCameraNotFoundText == kAbsentBodyText &&
            text::kOneCameraPressReasonText == kTwoBodiesOnlyText, "the sentences of the Live View with one body are the ones of capture_stage_text");
    Check(std::ranges::equal(Strings(section.at("rowKinds")), kinds), "liveRows index row kinds");
    const auto& limits = section.at("limits").object;
    Check(limits.at("maxRows").string == std::to_string(kWpdAgentV3MaxRows) && limits.at("maxTextBytes").string == std::to_string(kWpdAgentMaxTextBytes),
        "liveRows index limits");

    // The fixed tables are the ones before, the samples are not among the cases, and hello names none of the kinds.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the rows of the live view are outside the fixed tables");
    std::set<std::string> case_ids;
    for (const auto& item : index.object.at("cases").array) case_ids.insert(item.object.at("id").string);
    const auto hello = ReadFile(fixtures / "hello.response.json");
    for (const auto kind : kinds) {
        Check(hello.find(kind) == std::string::npos, "hello does not name a row kind of the live view", kind);
    }

    const auto count_of = [](const std::vector<WpdAgentV3Row>& rows, std::string_view kind) {
        return std::ranges::count_if(rows, [kind](const WpdAgentV3Row& row) { return row.kind == kind; });
    };
    const auto live_cameras = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::count_if(state.cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Live; });
    };
    const auto start_allowed = [](const WpdAgentV3StatePayload& state) {
        return std::ranges::any_of(state.presses, [](const auto& press) { return press.press == Press::StartLive && press.allowed; });
    };

    // The liveIdle row has its samples among the cases (the stopped states before any capture); the section names one of them.
    {
        const auto& id = section.at("liveIdleSampleInCases").string;
        Check(case_ids.contains(id), "the liveIdle sample of the section is one of the cases", id);
        const auto received = ParseWpdAgentV3Response(ReadFile(fixtures / (id + ".response.json")), Expectation::ForState("wd-0002", aliases));
        const auto* state = received.ok ? std::get_if<WpdAgentV3StatePayload>(&received.response.payload) : nullptr;
        Check(state != nullptr, id, "the liveIdle sample is a state: " + received.violation);
        if (state != nullptr) {
            Check(state->capture.status == WpdAgentV3CaptureStatus::None && !state->capture.result && live_cameras(*state) == 0 &&
                    std::ranges::all_of(state->cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Stopped; }) &&
                    start_allowed(*state), id, "the liveIdle sample is stopped with no capture and a pressable StartLive");
            Check(count_of(state->capture.rows, text::kLiveIdleRowKind) == 1 && !state->capture.rows.empty() &&
                    state->capture.rows.back().kind == text::kLiveIdleRowKind && state->capture.rows.back().text == text::kLiveIdleRowText, id,
                "capture.rows ends with the one liveIdle row, with the sentence of the table");
            Check(count_of(state->capture.rows, text::kLiveStartingRowKind) == 0 && count_of(state->capture.rows, text::kDrawingSwapRowKind) == 0, id,
                "the liveIdle sample has no other row of the live view");
        }
    }

    std::set<std::string> ids;
    std::set<std::string> sampled;
    std::size_t states = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "liveRows sample id is unique", id);
            Check(!case_ids.contains(id), "the liveRows samples are not among the cases", id);
            Check(fields.at("operation").string == "state" && fields.at("kind").string == "accept" && fields.at("resultCode").string == "AgentState", id,
                "a liveRows sample is an accepted state");
            Check(fields.at("response").string == id + ".response.json", id, "the sample is named by its id");
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases);
            Check(parsed.ok && parsed.request.operation == Operation::State, id, "the request is the state request");
            if (!parsed.ok) continue;
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.success && received.response.result_code == "AgentState", id, "the state is accepted");
            Check(Rewrite(received.response, expectation, aliases) == Compact(answer), id, "response byte round trip");
            const auto* state = std::get_if<WpdAgentV3StatePayload>(&received.response.payload);
            Check(state != nullptr, id, "the answer is a state");
            if (state == nullptr) continue;
            ++states;

            const auto& row_kind = fields.at("rowKind").string;
            sampled.insert(row_kind);
            const auto& rows = state->capture.rows;
            const std::vector<WpdAgentV3Row> none;
            const auto& result_rows = state->capture.result ? state->capture.result->rows : none;
            Check(rows.size() <= kWpdAgentV3MaxRows && result_rows.size() <= kWpdAgentV3MaxRows, id, "the rows are within the limit");
            // No sample of this section keeps a start of Live View: the liveHeld row has its own sample in the section dismissResult.
            Check(count_of(result_rows, text::kLiveHeldRowKind) == 0 && count_of(rows, text::kLiveHeldRowKind) == 0, id, "no liveHeld row");
            // The rows of capture.rows never stand in a result, and the row of a result never stands in capture.rows.
            Check(count_of(result_rows, text::kLiveStartingRowKind) == 0 && count_of(result_rows, text::kLiveIdleRowKind) == 0 &&
                    count_of(result_rows, text::kDrawingSwapRowKind) == 0 && count_of(rows, text::kLiveStoppedRowKind) == 0, id,
                "each row of the live view stands in its own list");

            if (row_kind == text::kLiveStartingRowKind) {
                // A start of Live View is on its way: no capture, a camera is starting and none is live yet.
                Check(state->capture.status == WpdAgentV3CaptureStatus::None && !state->capture.result, id, "no capture runs or is shown while Live starts");
                Check(std::ranges::any_of(state->cameras, [](const auto& camera) { return camera.state == WpdAgentCameraState::Starting; }) &&
                        live_cameras(*state) == 0, id, "a camera is starting and none is live");
                Check(count_of(rows, text::kLiveStartingRowKind) == 1 && count_of(rows, text::kLiveIdleRowKind) == 0 &&
                        count_of(rows, text::kDrawingSwapRowKind) == 0, id, "capture.rows has the one liveStarting row and no other row of the live view");
                const auto row = std::ranges::find_if(rows, [](const WpdAgentV3Row& item) { return item.kind == capture_stage_text::kLiveStartingRowKind; });
                if (row != rows.end()) {
                    // The seconds of the sample are 0 (the sample is written for a clock that stands still), in the words of LiveElapsedText.
                    Check(row->text.starts_with(text::kLiveStartingRowHead) && row->text.ends_with(text::kLiveStartingRowTail) &&
                            row->text == text::LiveStartingRowText(text::LiveElapsedText(0.0)), id,
                        "the liveStarting sentence is the head, the words of 0 seconds and the tail of the table");
                    Check(IsWpdAgentV3DisplayText(row->text), id, "the liveStarting sentence is a displayed sentence of the pipe");
                }
            } else if (row_kind == text::kDrawingSwapRowKind) {
                // The result of a pair capture was put away: the result stays in the state (the status stays ended) and the advice is the
                // last row of capture.rows. A position set by hand, or no position machine, is never advised away.
                Check(state->capture.status == WpdAgentV3CaptureStatus::Ended && state->capture.result.has_value() &&
                        !state->capture.result->one_camera.has_value(), id, "the result of a pair capture is in the state");
                Check(count_of(rows, text::kDrawingSwapRowKind) == 1 && !rows.empty() && rows.back().kind == text::kDrawingSwapRowKind &&
                        rows.back().text == text::kDrawingSwapRowText, id,
                    "capture.rows ends with the one drawingSwap row, with the sentence of the table");
                Check(count_of(rows, text::kLiveStartingRowKind) == 0 && count_of(rows, text::kLiveIdleRowKind) == 0, id,
                    "the sample has no other row of the live view in capture.rows");
                Check(count_of(result_rows, text::kLiveStoppedRowKind) == 0, id, "the result that was put away has no liveStopped row");
                Check(state->placement.source != WpdAgentV3PlacementSource::None && state->placement.source != WpdAgentV3PlacementSource::Manual, id,
                    "the position is one of the position machine and is not set by hand");
                if (!rows.empty()) Check(IsWpdAgentV3DisplayText(rows.back().text), id, "the drawingSwap sentence is a displayed sentence of the pipe");
            } else if (row_kind == text::kLiveStoppedRowKind) {
                // A result that keeps no start of Live View: no camera is live, StartLive can be pressed, and the last row of the result says
                // that the retake does not bring the picture back.
                Check(state->capture.status == WpdAgentV3CaptureStatus::Ended && state->capture.result.has_value() && !result_rows.empty(), id,
                    "the state has a result with rows");
                if (!result_rows.empty()) {
                    Check(result_rows.back().kind == text::kLiveStoppedRowKind && result_rows.back().text == text::kLiveStoppedRowText, id,
                        "the last row of the result is the liveStopped row, with the sentence of the table");
                    Check(IsWpdAgentV3DisplayText(result_rows.back().text), id, "the liveStopped sentence is a displayed sentence of the pipe");
                }
                Check(count_of(result_rows, text::kLiveStoppedRowKind) == 1, id, "the result has one liveStopped row");
                Check(state->capture.result.has_value() &&
                        std::ranges::find(state->capture.result->choices, WpdAgentV3Choice::Retake) != state->capture.result->choices.end(), id,
                    "a result with a liveStopped row offers a retake");
                Check(live_cameras(*state) == 0 && start_allowed(*state), id, "no camera is live and StartLive can be pressed");
                Check(count_of(rows, text::kLiveStartingRowKind) == 0 && count_of(rows, text::kLiveIdleRowKind) == 0 &&
                        count_of(rows, text::kDrawingSwapRowKind) == 0, id, "the result is shown, so capture.rows has no row of the live view");
            } else if (row_kind == kCameraMissingKind) {
                // The Live View runs with one body of the registered two (#460): the body that was not found when it started is stopped in
                // the state, with no frame and no failure text, and everything that only two bodies can do says why with a sentence that
                // names no camera. The counts of the cameras, the presses and the codes are the fixed ones.
                Check(state->capture.status == WpdAgentV3CaptureStatus::None && !state->capture.result, id, "no capture runs or is shown");
                Check(state->cameras.size() == 2U && live_cameras(*state) == 1, id, "one of the two cameras is live");
                const auto absent = std::ranges::find_if(state->cameras, [](const auto& camera) { return camera.state != WpdAgentCameraState::Live; });
                Check(absent != state->cameras.end() && absent->state == WpdAgentCameraState::Stopped && absent->frame_count == 0U &&
                        !absent->frame_age_ms.has_value() && absent->failure_text.empty(), id,
                    "the body that was not found is stopped with no frame and no failure text");
                if (absent != state->cameras.end()) {
                    const auto absent_index = static_cast<std::size_t>(absent - state->cameras.begin());
                    const auto present_index = 1U - absent_index;
                    Check(count_of(rows, kCameraMissingKind) == 1 && rows.size() == 1U && rows.front().text == kCameraMissingText, id,
                        "capture.rows is the one cameraMissing row, with the sentence of the document");
                    Check(IsWpdAgentV3DisplayText(rows.front().text), id, "the cameraMissing sentence is a displayed sentence of the pipe");
                    Check(count_of(rows, text::kLiveStartingRowKind) == 0 && count_of(rows, text::kLiveIdleRowKind) == 0 &&
                            count_of(rows, text::kDrawingSwapRowKind) == 0, id, "the sample has no other row of the live view");

                    // The presses: the Live View runs, so StopLive is allowed and StartLive is not; the four that need both bodies are
                    // refused with the one sentence for two bodies only; the three focus presses are the present body's.
                    const auto press_of = [&](Press press) -> const WpdAgentV3PressStatus& { return state->presses[static_cast<std::size_t>(press)]; };
                    Check(press_of(Press::StopLive).allowed && !press_of(Press::StartLive).allowed, id, "StopLive is allowed and StartLive is not");
                    for (const auto press : {Press::StepPosition, Press::CapturePair, Press::ReturnToAutomatic, Press::AutoAdjust}) {
                        Check(!press_of(press).allowed && press_of(press).reason == kTwoBodiesOnlyText, id,
                            "a press that needs both bodies is refused with the sentence for two bodies only");
                    }
                    Check(!state->capture.allowed.allowed && state->capture.allowed.code == Code::CompositeNotReady &&
                            state->capture.allowed.reason == kTwoBodiesOnlyText, id,
                        "capture.allowed is the CapturePair row, with the code compositeNotReady");
                    for (const auto press : {Press::AutoFocus, Press::FocusNear, Press::FocusFar}) {
                        Check(press_of(press).allowed, id, "the focus presses are allowed for the body that is live");
                    }
                    const auto& present_focus = state->focus[present_index];
                    const auto& absent_focus = state->focus[absent_index];
                    Check(present_focus.auto_focus.allowed && present_focus.focus_near.allowed && present_focus.focus_far.allowed, id,
                        "the focus row of the live body is allowed");
                    Check(!absent_focus.auto_focus.allowed && !absent_focus.focus_near.allowed && !absent_focus.focus_far.allowed &&
                            absent_focus.auto_focus.reason == kAbsentBodyText && absent_focus.focus_near.reason == kAbsentBodyText &&
                            absent_focus.focus_far.reason == kAbsentBodyText && absent_focus.status == WpdAgentV3FocusStatus::Idle &&
                            absent_focus.text.empty(), id, "the focus row of the body that was not found says so in all three presses");
                    Check(state->level[absent_index].text == kAbsentBodyText && state->level[present_index].text != kAbsentBodyText, id,
                        "the level line of the body that was not found says so, and the other one does not");

                    // No joined picture is made: the composite is unavailable, with the unconfirmed row and one status row.
                    const auto& composite = state->composite;
                    Check(composite.status == WpdAgentV2CompositeStatus::Unavailable && composite.frame_number == 0U && composite.rows.size() == 2U &&
                            composite.rows[0].kind == "unconfirmed" && composite.rows[1].kind == "status" &&
                            composite.rows[1].text == kOneBodyJoinedText, id,
                        "the composite is unavailable with the status row that says no joined picture is made");
                    for (const auto sentence : {kCameraMissingText, kOneBodyJoinedText, kAbsentBodyText, kTwoBodiesOnlyText}) {
                        Check(sentence.size() <= kWpdAgentMaxTextBytes && IsWpdAgentV3DisplayText(std::string(sentence)), id,
                            "each sentence of the state is a displayed sentence of the pipe and names no camera");
                    }
                }
            } else {
                Check(false, id, "the row kind of a liveRows sample is one of liveStarting, drawingSwap, liveStopped and cameraMissing");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(states == 5U && sampled == std::set<std::string>{"cameraMissing", "drawingSwap", "liveStarting", "liveStopped"}, "liveRows sample counts",
        std::to_string(states) + " states of " + std::to_string(sampled.size()) + " row kinds");
}

// The sentences of the hand adjustment of the result screen (#445), pinned as written: the Agent makes them with result_adjust_text and
// the screen shows what it is given, so a change of a sentence is a change of these lines. Each is a displayed sentence of the pipe.
void CheckResultAdjustSentences() {
    const auto displayed = [](const std::string& sentence, const char* what) {
        Check(IsWpdAgentV3DisplayText(sentence), "a sentence of the hand adjustment is a displayed sentence of the pipe", what);
    };
    const auto sentence = [&](const std::string& actual, const std::string& expected, const char* what) {
        Check(actual == expected, "a sentence of the hand adjustment is the sentence of the document", what);
        displayed(actual, what);
    };
    sentence(result_adjust_text::HeadingText(), "つなぎ目が合っていない時だけ、位置を手で直して作り直せます", "heading");
    sentence(result_adjust_text::OnlyThisSheetText(), "この手直しは、この 1 枚だけに使います。次の撮影には使いません", "scope of the adjustment");
    sentence(result_adjust_text::OnlyThisSheetText(true),
        "この手直しは、この 1 枚だけに使います。次の撮影とライブの映像にも使う時は、［この位置を校正に入れる］を押してください",
        "scope of the adjustment with the keep");
    sentence(result_adjust_text::EnteredText(a0::m2::experimental::HandCounts{}), "手直し: なし", "nothing entered");
    sentence(result_adjust_text::CheckingText(), "押したことを受け付けました。位置を確かめています…", "checking");
    sentence(result_adjust_text::RemakingReasonText(), "保存した 2 枚の写真から作り直しています（カメラは使いません）", "remaking reason");
    sentence(result_adjust_text::RemakingText(0U), "保存した 2 枚の写真から作り直しています（カメラは使いません）… 0 秒", "remaking at 0 seconds");
    sentence(result_adjust_text::RemakingText(37U), "保存した 2 枚の写真から作り直しています（カメラは使いません）… 37 秒", "remaking at 37 seconds");
    sentence(result_adjust_text::RemakeFailureReasonText(result_adjust_text::RemakeFailure::prior_changed), "保存した写真か記録が撮影の時と違います", "failure: prior changed");
    sentence(result_adjust_text::RemakeFailureReasonText(result_adjust_text::RemakeFailure::composite_unavailable), "合成を作れませんでした", "failure: composite");
    sentence(result_adjust_text::RemakeFailureReasonText(result_adjust_text::RemakeFailure::write_failed), "記録を書けませんでした", "failure: write");
    sentence(result_adjust_text::RemakeFailureReasonText(result_adjust_text::RemakeFailure::internal), "内部のエラーです（詳細はログ）", "failure: internal");
    sentence(result_adjust_text::RemakeFailedText(result_adjust_text::RemakeFailure::write_failed),
        "作り直せませんでした（理由: 記録を書けませんでした）。前の合成はそのまま残っています", "remake failed");
    sentence(result_adjust_text::NotOfferedText(),
        "この合成は手直しの対象外です（撮影の時に位置が決まっていなかったため）。撮り直す前に、ライブの映像で位置を直してください", "not offered");
    sentence(result_adjust_text::ConditionChangedText(), "校正が撮影の時と変わったため、作り直せません。撮り直してください", "condition changed");

    // The row of the version of a made-again composite is said by capture_stage_text, with the version in it.
    Check(capture_stage_text::AgentRevisionRowText(2U) == "保存した 2 枚の写真から作り直した合成です（版 2）", "the row of version 2");
    Check(capture_stage_text::AgentRevisionRowText(999U) == "保存した 2 枚の写真から作り直した合成です（版 999）", "the row of version 999");
    displayed(capture_stage_text::AgentRevisionRowText(999U), "version row");

    // The four reasons of a failed remake are four different words, and none of them carries what a displayed sentence may not.
    std::set<std::string> reasons;
    for (const auto failure : {result_adjust_text::RemakeFailure::prior_changed, result_adjust_text::RemakeFailure::composite_unavailable,
             result_adjust_text::RemakeFailure::write_failed, result_adjust_text::RemakeFailure::internal}) {
        reasons.insert(result_adjust_text::RemakeFailureReasonText(failure));
    }
    Check(reasons.size() == 4U, "the four reasons of a failed remake are different");
}

// ---------------------------------------------------------------------------
// The preview of the seam crops of the result screen (optional, #446): the operation `resultPreview`
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kPreviewParts{.result_preview = true};

using PreviewStatus = WpdAgentV3ResultPreviewStatus;
using PreviewSlot = WpdAgentV3SeamCropSlot;

// A fake JPEG of `size` bytes: SOI, filler, EOI. It is never decoded.
std::string PreviewFakeJpeg(std::size_t size) {
    std::string jpeg(size, '\x11');
    jpeg[0] = static_cast<char>(0xFF);
    jpeg[1] = static_cast<char>(0xD8);
    jpeg[size - 2U] = static_cast<char>(0xFF);
    jpeg[size - 1U] = static_cast<char>(0xD9);
    return jpeg;
}

std::string PreviewBase64(const std::string& jpeg) {
    return EncodeWpdAgentBase64(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(jpeg.data()), jpeg.size()));
}

// The answer to `resultPreview` the way the Agent makes it for a preview that is shown and a crop that was asked for.
WpdAgentV3ResultPreview PreviewAnswer(bool with_crop = true) {
    WpdAgentV3ResultPreview answer;
    answer.run_id = "run-111-1";
    answer.revision = 1U;
    answer.preview_serial = 5U;
    answer.status = PreviewStatus::Shown;
    answer.rows = {result_preview_text::ShownText(1U), result_preview_text::PhotoCorrectionMayDifferText()};
    if (with_crop) {
        WpdAgentV3ResultPreviewCrop crop;
        crop.place.slot = PreviewSlot::Middle;
        crop.place.left = 480U;
        crop.place.top = 300U;
        crop.place.width = 32U;
        crop.place.height = 16U;
        crop.place.seam_index = 16U;
        crop.place.label = "中 行 300〜315 / 中央の列 496";
        crop.jpeg = PreviewFakeJpeg(64U);
        answer.crop = std::move(crop);
    }
    return answer;
}

bool PreviewWriterRefuses(const WpdAgentV3ResultPreview& answer) {
    return CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultPreviewResponse("wd-8601", answer)); });
}

void CheckResultPreviewOperation(const std::vector<std::string>& aliases) {
    // The names and the tables: the operation is outside the fixed tables, which keep their size, and it has no press.
    Check(WpdAgentV3OperationName(Operation::ResultPreview) == "resultPreview" && WpdAgentV3OperationFromName("resultPreview") == Operation::ResultPreview &&
        WpdAgentV3SuccessCode(Operation::ResultPreview) == "ResultPreview" && kWpdAgentV3ResultResultPreview == "ResultPreview" &&
        !WpdAgentV3OperationFromName("ResultPreview") && !WpdAgentV3OperationFromName("resultpreview"), "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[14] == "resultPreview" && kWpdAgentV3OperationNames[16] == "compositeOverlap" &&
        static_cast<std::size_t>(Operation::ResultPreview) == static_cast<std::size_t>(Operation::ResultAdjust) + 1U,
        "the new operation follows resultAdjust and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the preview is outside the fixed tables");
    for (const auto operation : {Operation::Hello, Operation::AfArea, Operation::AfAreaJoined, Operation::AfAreaMarks, Operation::Calibration,
             Operation::ResultAdjust}) {
        Check(WpdAgentV3SuccessCode(operation) != WpdAgentV3SuccessCode(Operation::ResultPreview), "the answer has a name of its own");
    }
    Check(kWpdAgentV3ResultPreviewStatusNames.size() == 5U && WpdAgentV3ResultPreviewStatusName(PreviewStatus::None) == "none" &&
        WpdAgentV3ResultPreviewStatusName(PreviewStatus::Loading) == "loading" && WpdAgentV3ResultPreviewStatusName(PreviewStatus::Drawing) == "drawing" &&
        WpdAgentV3ResultPreviewStatusName(PreviewStatus::Shown) == "shown" && WpdAgentV3ResultPreviewStatusName(PreviewStatus::Failed) == "failed" &&
        WpdAgentV3ResultPreviewStatusFromName("shown") == PreviewStatus::Shown && !WpdAgentV3ResultPreviewStatusFromName("Shown") &&
        !WpdAgentV3ResultPreviewStatusFromName("ready"), "the status names are exact");

    // The two fields: the slot (a crop of the table or null) and the number, read, and written back to the same bytes.
    const std::string id = "wd-8601";
    const auto payload = [](std::string_view slot, std::string_view serial) {
        return "{\"slot\":" + std::string(slot) + ",\"previewSerial\":" + std::string(serial) + "}";
    };
    const std::array<std::pair<std::string_view, std::optional<PreviewSlot>>, 4> slots{{
        {"null", std::nullopt}, {"\"top\"", PreviewSlot::Top}, {"\"middle\"", PreviewSlot::Middle}, {"\"bottom\"", PreviewSlot::Bottom}}};
    for (const auto& [slot_text, slot] : slots) {
        const auto text = RecalOperationRequest("resultPreview", payload(slot_text, "5"), id);
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kPreviewParts);
        Check(read.ok && read.request.operation == Operation::ResultPreview && read.request.preview_slot == slot && read.request.preview_serial == 5U &&
            BuildWpdAgentV3Request(read.request) == text, "the request is read and round trips to the same bytes", slot_text);
    }
    for (const std::string_view serial : {"0", "2147483647"}) {
        const auto text = RecalOperationRequest("resultPreview", payload("null", serial), id);
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kPreviewParts);
        Check(read.ok && BuildWpdAgentV3Request(read.request) == text, "the smallest and the largest serial are read", serial);
    }

    // Refused by form: a field that is not part of the operation, one that is missing, a slot that is not in the table, a number out of range.
    const auto refused_with = [&](const std::string& text, Rejection expected) {
        const auto read = ParseWpdAgentV3Request(text, aliases, false, false, false, kPreviewParts);
        return !read.ok && read.rejection == expected;
    };
    const auto op = [&](const std::string& body) { return RecalOperationRequest("resultPreview", body, id); };
    Check(refused_with(op("{\"slot\":null,\"previewSerial\":5,\"extra\":1}"), Rejection::UnexpectedField), "a field that is not part of the operation");
    Check(refused_with(op("{\"slot\":null}"), Rejection::UnexpectedField), "the serial is missing");
    Check(refused_with(op("{\"previewSerial\":5}"), Rejection::UnexpectedField), "the slot is missing");
    Check(refused_with(op("{}"), Rejection::UnexpectedField), "no field at all");
    Check(refused_with(op("{\"slot\":null,\"previewSerial\":5,\"runId\":\"run-111-1\"}"), Rejection::UnexpectedField), "a run selector is refused");
    for (const std::string_view slot : {"\"left\"", "\"Top\"", "\"\"", "\"top \"", "0", "true", "[]"}) {
        Check(refused_with(op(payload(slot, "5")), Rejection::InvalidFieldType), "a slot that is not top, middle, bottom or null", slot);
    }
    for (const std::string_view serial : {"-1", "2147483648", "1.5", "\"5\"", "null", "true"}) {
        Check(refused_with(op(payload("null", serial)), Rejection::InvalidFieldType), "a serial that is not a whole number from 0 to 2^31 - 1", serial);
    }

    // The operation is opened by its own part only, and its part opens no other operation.
    const auto text = op(payload("\"middle\"", "5"));
    const auto no_part = ParseWpdAgentV3Request(text, aliases);
    Check(!no_part.ok && no_part.rejection == Rejection::UnsupportedOperation, "an Agent without the preview does not know the operation");
    Check(!ParseWpdAgentV3Request(text, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true}, WpdAgentV3OptionalParts{.af_area_marks = true},
             WpdAgentV3OptionalParts{.result_adjust = true}}) {
        const auto wrong = ParseWpdAgentV3Request(text, aliases, false, false, false, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    for (const std::string_view other : {"afArea", "afAreaJoined", "afAreaMarks", "calibration", "oneCameraCapture", "resultAdjust"}) {
        Check(!ParseWpdAgentV3Request(RecalOperationRequest(other, "{}"), aliases, false, false, false, kPreviewParts).ok,
            "the preview does not open another operation", other);
    }

    // The writer refuses a value that the reader would refuse.
    WpdAgentV3Request built;
    built.request_id = "wd-8001";
    built.operation = Operation::ResultPreview;
    built.preview_slot = PreviewSlot::Middle;
    built.preview_serial = 5U;
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a complete request is written");
    const auto broken = [&](const std::function<void(WpdAgentV3Request&)>& change) {
        auto copy = built;
        change(copy);
        return CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(copy)); });
    };
    Check(broken([](auto& r) { r.preview_serial = kWpdAgentV3MaxCounter + 1U; }), "a serial past the limit is not written");
    Check(broken([](auto& r) { r.preview_slot = static_cast<PreviewSlot>(9); }), "a slot that is not in the table is not written");
    Check(broken([](auto& r) { r.request_id = "bad id"; }), "a request id of the wrong shape is not written");
    auto state_only = built;
    state_only.preview_slot.reset();
    Check(BuildWpdAgentV3Request(state_only) == RecalOperationRequest("resultPreview", payload("null", "5"), "wd-8001"), "a request for the state only has a null slot");

    // The refusals the client reads: the common ones; the operation names no camera and has no press.
    const auto expectation = Expectation::ForResultPreview("wd-8001");
    for (const auto code : {Rejection::UnexpectedField, Rejection::InvalidFieldType, Rejection::UnsupportedOperation}) {
        Check(ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok, "a refusal of the operation is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownCameraAlias, Rejection::UnknownPress, Rejection::UnknownDirection}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, "wd-8001"), expectation).ok, "a refusal the operation does not have is refused",
            WpdAgentV3RejectionCode(code));
    }
}

void CheckResultPreviewAnswer(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const std::string id = "wd-8601";
    const auto expectation = Expectation::ForResultPreview(id);
    const auto answer = PreviewAnswer();
    Check(CheckWpdAgentV3ResultPreview(answer) == nullptr, "the answer of the Agent keeps the rules");
    Check(!PreviewWriterRefuses(answer), "an answer that keeps the rules is written");
    const auto bytes = BuildWpdAgentV3ResultPreviewResponse(id, answer);
    Check(bytes.find("\"payload\":{\"runId\":\"run-111-1\",\"revision\":1,\"previewSerial\":5,\"status\":\"shown\",\"rows\":[") != std::string::npos &&
        bytes.find("],\"crop\":{\"slot\":\"middle\",\"left\":480,\"top\":300,\"width\":32,\"height\":16,\"seamIndex\":16,\"label\":") != std::string::npos &&
        bytes.find(",\"frameBytes\":64,\"frameBase64\":\"") != std::string::npos, "the fields are written in the order of the document");

    // The reader reads what the writer wrote, picture included, and writes it back to the same bytes (the C# reader reads the same files).
    const auto read = ParseWpdAgentV3Response(bytes, expectation);
    Check(read.ok && read.response.success && read.response.result_code == "ResultPreview", "the answer is read", read.violation);
    const auto* payload = read.ok ? std::get_if<WpdAgentV3ResultPreview>(&read.response.payload) : nullptr;
    Check(payload != nullptr && payload->crop.has_value() && payload->crop->jpeg == answer.crop->jpeg && payload->status == PreviewStatus::Shown &&
        payload->preview_serial == 5U && payload->crop->place.slot == PreviewSlot::Middle && payload->crop->place.seam_index == 16U &&
        BuildWpdAgentV3ResultPreviewResponse(id, *payload) == bytes, "the answer is read back as it was written");
    Check(!ParseWpdAgentV3Response(bytes, Expectation::ForResultAdjust(id)).ok && !ParseWpdAgentV3Response(bytes, Expectation::ForAfAreaMarks(id, aliases)).ok &&
        !ParseWpdAgentV3Response(bytes, Expectation::ForResultPreview("wd-8602")).ok, "the answer is not the answer of another operation or request");

    // The sentences of the samples are the ones of result_preview_text.
    const auto row_of = [&](const char* file, std::size_t index) {
        const auto root = Parse(ReadFile(fixtures / file));
        return root.object.at("payload").object.at("rows").array.at(index).string;
    };
    using Failure = result_preview_text::Failure;
    Check(row_of("result-preview-saved.response.json", 0) == result_preview_text::SavedText(1U), "the row of a result without a preview");
    Check(row_of("result-preview-loading.response.json", 0) == result_preview_text::LoadingText(), "the row of the photos that are read");
    Check(row_of("result-preview-drawing.response.json", 0) == result_preview_text::DrawingText(false), "the row of a preview that is drawn");
    Check(row_of("result-preview-drawing-again.response.json", 0) == result_preview_text::DrawingText(true), "the row of a preview that is drawn again");
    for (const char* file : {"result-preview-shown.response.json", "result-preview-shown-crop.response.json", "result-preview-shown-other-serial.response.json"}) {
        Check(row_of(file, 0) == result_preview_text::ShownText(1U) && row_of(file, 1) == result_preview_text::PhotoCorrectionMayDifferText(), file,
            "the rows of a preview that is shown");
    }
    Check(row_of("result-preview-failed.response.json", 0) == result_preview_text::FailedText(Failure::photos_changed), "the row of a preview that failed");

    // The rules that the answer decides alone: the writer refuses what the check refuses.
    const auto refuses = [&](const std::function<void(WpdAgentV3ResultPreview&)>& change) {
        auto copy = answer;
        change(copy);
        return PreviewWriterRefuses(copy) && CheckWpdAgentV3ResultPreview(copy) != nullptr;
    };
    const auto accepts = [&](const std::function<void(WpdAgentV3ResultPreview&)>& change) {
        auto copy = answer;
        change(copy);
        return !PreviewWriterRefuses(copy) && CheckWpdAgentV3ResultPreview(copy) == nullptr;
    };
    Check(refuses([](auto& a) { a.revision.reset(); }), "a run without a version");
    Check(refuses([](auto& a) { a.run_id.reset(); }), "a version without a run");
    Check(refuses([](auto& a) { a.run_id = "latest"; }), "a run that is not a run id");
    Check(refuses([](auto& a) { a.revision = 0U; }), "a version of 0");
    Check(refuses([](auto& a) { a.revision = kWpdAgentV3MaxResultRevision + 1U; }), "a version past the limit");
    Check(accepts([](auto& a) { a.revision = kWpdAgentV3MaxResultRevision; }), "the largest version");
    Check(refuses([](auto& a) { a.preview_serial = kWpdAgentV3MaxCounter + 1U; }), "a serial past the limit");
    Check(accepts([](auto& a) { a.preview_serial = kWpdAgentV3MaxCounter; }), "the largest serial");
    Check(accepts([](auto& a) { a.preview_serial = 0U; }), "the smallest serial");
    Check(refuses([](auto& a) { a.status = static_cast<PreviewStatus>(9); }), "a status that is not in the table");
    Check(refuses([](auto& a) { a.run_id.reset(); a.revision.reset(); }), "a shown preview without a result");
    Check(refuses([](auto& a) { a.run_id.reset(); a.revision.reset(); a.status = PreviewStatus::None; a.crop.reset(); }), "an answer without a result has rows");
    Check(accepts([](auto& a) { a.run_id.reset(); a.revision.reset(); a.status = PreviewStatus::None; a.rows.clear(); a.crop.reset(); a.preview_serial = 0U; }),
        "an answer without a result that says nothing");
    Check(refuses([](auto& a) { a.rows.assign(kWpdAgentV3MaxRows + 1U, "x"); }), "more rows than the limit");
    Check(accepts([](auto& a) { a.rows.assign(kWpdAgentV3MaxRows, "x"); }), "as many rows as the limit");
    Check(refuses([](auto& a) { a.rows = {std::string(kWpdAgentMaxTextBytes + 1U, 'x')}; }), "a row longer than the limit");
    Check(refuses([](auto& a) { a.rows = {std::string()}; }), "an empty row");
    Check(refuses([](auto& a) { a.rows = {"line\nbreak"}; }), "a row with a control character");
    Check(accepts([](auto& a) { a.crop.reset(); }), "a shown preview without a crop (no crop was asked for)");
    Check(!CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultPreviewResponse("wd-0001", answer)); }), "the request id of the answer is a request id");
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3ResultPreviewResponse("bad id", answer)); }), "a request id of the wrong shape is not written");

    // A crop is there only while the preview is shown (T-P8): none of the other four statuses may carry one.
    for (const auto status : {PreviewStatus::None, PreviewStatus::Loading, PreviewStatus::Drawing, PreviewStatus::Failed}) {
        Check(refuses([status](auto& a) { a.status = status; }), "a crop on a status that is not shown", WpdAgentV3ResultPreviewStatusName(status));
        Check(accepts([status](auto& a) { a.status = status; a.crop.reset(); }), "a status that is not shown without a crop", WpdAgentV3ResultPreviewStatusName(status));
    }

    // The picture of the crop (T-P8): a JPEG of at most 256 KiB, SOI first and EOI last, a side of at most 1024.
    Check(accepts([](auto& a) { a.crop->jpeg = PreviewFakeJpeg(kWpdAgentMaxFrameBytes); }), "a picture of the largest size");
    Check(refuses([](auto& a) { a.crop->jpeg = PreviewFakeJpeg(kWpdAgentMaxFrameBytes + 1U); }), "a picture past 256 KiB");
    Check(accepts([](auto& a) { a.crop->jpeg = PreviewFakeJpeg(4U); }), "the smallest picture");
    Check(refuses([](auto& a) { a.crop->jpeg = std::string("\xFF\xD8\xFF", 3U); }), "a picture of 3 bytes");
    Check(refuses([](auto& a) { a.crop->jpeg.clear(); }), "an empty picture");
    Check(refuses([](auto& a) { a.crop->jpeg[0] = '\x00'; }), "a picture that does not start with SOI");
    Check(refuses([](auto& a) { a.crop->jpeg[1] = '\xD9'; }), "a picture whose second byte is not D8");
    Check(refuses([](auto& a) { a.crop->jpeg.back() = '\x00'; }), "a picture that does not end with EOI");
    Check(accepts([](auto& a) { a.crop->place.width = kWpdAgentMaxFrameDimension; a.crop->place.seam_index = 0U; }), "a width of 1024");
    Check(refuses([](auto& a) { a.crop->place.width = kWpdAgentMaxFrameDimension + 1U; }), "a width past 1024");
    Check(accepts([](auto& a) { a.crop->place.height = kWpdAgentMaxFrameDimension; }), "a height of 1024");
    Check(refuses([](auto& a) { a.crop->place.height = kWpdAgentMaxFrameDimension + 1U; }), "a height past 1024");
    Check(refuses([](auto& a) { a.crop->place.width = 0U; a.crop->place.seam_index = 0U; }), "a width of 0");
    Check(refuses([](auto& a) { a.crop->place.height = 0U; }), "a height of 0");
    Check(refuses([](auto& a) { a.crop->place.seam_index = a.crop->place.width; }), "a seam column outside the crop");
    Check(accepts([](auto& a) { a.crop->place.seam_index = a.crop->place.width - 1U; }), "a seam column at the edge of the crop");
    Check(refuses([](auto& a) { a.crop->place.left = kWpdAgentV3SeamViewMaxDimension; }), "a crop that leaves the picture on the right");
    Check(accepts([](auto& a) { a.crop->place.left = kWpdAgentV3SeamViewMaxDimension - a.crop->place.width; }), "a crop at the right edge of the picture");
    Check(refuses([](auto& a) { a.crop->place.top = kWpdAgentV3SeamViewMaxDimension; }), "a crop that leaves the picture at the bottom");
    Check(refuses([](auto& a) { a.crop->place.slot = static_cast<PreviewSlot>(9); }), "a slot that is not in the table");
    Check(refuses([](auto& a) { a.crop->place.label.clear(); }), "an empty label");
    Check(refuses([](auto& a) { a.crop->place.label = "line\nbreak"; }), "a label with a control character");
    Check(accepts([](auto& a) { a.crop->place.slot = PreviewSlot::Top; }), "a crop of the slot top");
    Check(accepts([](auto& a) { a.crop->place.slot = PreviewSlot::Bottom; }), "a crop of the slot bottom");

    // The response stays inside the limit of the pipe, whatever the picture: the largest picture fits.
    {
        auto largest = answer;
        largest.crop->jpeg = PreviewFakeJpeg(kWpdAgentMaxFrameBytes);
        const auto text = BuildWpdAgentV3ResultPreviewResponse(id, largest);
        Check(text.size() <= kWpdAgentMaxResponseBytes, "the answer with the largest picture is inside the limit of a response", std::to_string(text.size()));
        const auto largest_read = ParseWpdAgentV3Response(text, expectation);
        Check(largest_read.ok, "the answer with the largest picture is read", largest_read.violation);
    }

    // The reader: the six fields only, each of its type and range, and the same rules as the writer.
    const char* const sample = "result-preview-shown-crop.response.json";
    const char* const state_sample = "result-preview-shown.response.json";
    CheckMutation(fixtures, sample, expectation, "an extra field of the answer",
        [](JsonValue& root) { At(root, {"payload"}).object["extra"] = Value(JsonKind::number, "1"); });
    for (const char* field : {"runId", "revision", "previewSerial", "status", "rows", "crop"}) {
        CheckMutation(fixtures, sample, expectation, field, [field](JsonValue& root) { At(root, {"payload"}).object.erase(field); });
    }
    CheckMutation(fixtures, sample, expectation, "an extra field of the crop",
        [](JsonValue& root) { At(root, {"payload", "crop"}).object["extra"] = Value(JsonKind::number, "1"); });
    for (const char* field : {"slot", "left", "top", "width", "height", "seamIndex", "label", "frameBytes", "frameBase64"}) {
        CheckMutation(fixtures, sample, expectation, field, [field](JsonValue& root) { At(root, {"payload", "crop"}).object.erase(field); });
    }
    CheckMutation(fixtures, sample, expectation, "a status that is not in the table",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "ready"); });
    CheckMutation(fixtures, sample, expectation, "a status spelled in capitals",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "Shown"); });
    for (const char* status : {"none", "loading", "drawing", "failed"}) {
        // A crop on a status that is not shown.
        CheckMutation(fixtures, sample, expectation, status,
            [status](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, status); });
    }
    CheckMutation(fixtures, sample, expectation, "a negative serial",
        [](JsonValue& root) { At(root, {"payload", "previewSerial"}) = Value(JsonKind::number, "-1"); });
    CheckMutation(fixtures, sample, expectation, "a serial past the limit",
        [](JsonValue& root) { At(root, {"payload", "previewSerial"}) = Value(JsonKind::number, "2147483648"); });
    CheckMutation(fixtures, sample, expectation, "a serial that is not whole",
        [](JsonValue& root) { At(root, {"payload", "previewSerial"}) = Value(JsonKind::number, "1.5"); });
    CheckMutation(fixtures, sample, expectation, "a version of 0",
        [](JsonValue& root) { At(root, {"payload", "revision"}) = Value(JsonKind::number, "0"); });
    CheckMutation(fixtures, sample, expectation, "a version past the limit",
        [](JsonValue& root) { At(root, {"payload", "revision"}) = Value(JsonKind::number, "1000"); });
    CheckMutation(fixtures, sample, expectation, "a version without a run",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::null_value); });
    CheckMutation(fixtures, sample, expectation, "a run that is not a run id",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "latest"); });
    CheckMutation(fixtures, "result-preview-none.response.json", expectation, "a run without a version",
        [](JsonValue& root) { At(root, {"payload", "runId"}) = Value(JsonKind::string, "run-111-1"); });
    CheckMutation(fixtures, "result-preview-none.response.json", expectation, "an answer without a result that is not none",
        [](JsonValue& root) { At(root, {"payload", "status"}) = Value(JsonKind::string, "failed"); });
    CheckMutation(fixtures, "result-preview-none.response.json", expectation, "an answer without a result that says a row",
        [](JsonValue& root) { At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::string, "text")); });
    CheckMutation(fixtures, state_sample, expectation, "a row that is not a string",
        [](JsonValue& root) { At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::number, "1")); });
    CheckMutation(fixtures, state_sample, expectation, "more rows than the limit", [](JsonValue& root) {
        for (std::size_t index = 0; index <= kWpdAgentV3MaxRows; ++index) At(root, {"payload", "rows"}).array.push_back(Value(JsonKind::string, "x"));
    });
    CheckMutation(fixtures, state_sample, expectation, "a crop that is not an object",
        [](JsonValue& root) { At(root, {"payload", "crop"}) = Value(JsonKind::string, "none"); });
    CheckMutation(fixtures, sample, expectation, "a crop of a slot that is not in the table",
        [](JsonValue& root) { At(root, {"payload", "crop", "slot"}) = Value(JsonKind::string, "left"); });
    CheckMutation(fixtures, sample, expectation, "a crop of a slot spelled in capitals",
        [](JsonValue& root) { At(root, {"payload", "crop", "slot"}) = Value(JsonKind::string, "Middle"); });
    CheckMutation(fixtures, sample, expectation, "a width past 1024",
        [](JsonValue& root) { At(root, {"payload", "crop", "width"}) = Value(JsonKind::number, "1025"); });
    CheckMutation(fixtures, sample, expectation, "a height past 1024",
        [](JsonValue& root) { At(root, {"payload", "crop", "height"}) = Value(JsonKind::number, "1025"); });
    CheckMutation(fixtures, sample, expectation, "a width of 0",
        [](JsonValue& root) { At(root, {"payload", "crop", "width"}) = Value(JsonKind::number, "0"); });
    CheckMutation(fixtures, sample, expectation, "a seam column outside the crop",
        [](JsonValue& root) { At(root, {"payload", "crop", "seamIndex"}) = Value(JsonKind::number, "32"); });
    CheckMutation(fixtures, sample, expectation, "a crop that leaves the picture",
        [](JsonValue& root) { At(root, {"payload", "crop", "left"}) = Value(JsonKind::number, "65535"); });
    CheckMutation(fixtures, sample, expectation, "a negative left",
        [](JsonValue& root) { At(root, {"payload", "crop", "left"}) = Value(JsonKind::number, "-1"); });
    CheckMutation(fixtures, sample, expectation, "a label that is empty",
        [](JsonValue& root) { At(root, {"payload", "crop", "label"}) = Value(JsonKind::string, ""); });
    CheckMutation(fixtures, sample, expectation, "a label that is not a string",
        [](JsonValue& root) { At(root, {"payload", "crop", "label"}) = Value(JsonKind::null_value); });
    CheckMutation(fixtures, sample, expectation, "a byte count that is not the picture's",
        [](JsonValue& root) { At(root, {"payload", "crop", "frameBytes"}) = Value(JsonKind::number, "645"); });
    CheckMutation(fixtures, sample, expectation, "a byte count of 3",
        [](JsonValue& root) { At(root, {"payload", "crop", "frameBytes"}) = Value(JsonKind::number, "3"); });
    CheckMutation(fixtures, sample, expectation, "a picture that is not base64",
        [](JsonValue& root) { At(root, {"payload", "crop", "frameBase64"}) = Value(JsonKind::string, "!!!!"); });
    CheckMutation(fixtures, sample, expectation, "a picture that is a number",
        [](JsonValue& root) { At(root, {"payload", "crop", "frameBase64"}) = Value(JsonKind::number, "1"); });
    const auto set_picture = [](JsonValue& root, const std::string& jpeg) {
        At(root, {"payload", "crop", "frameBytes"}) = Value(JsonKind::number, std::to_string(jpeg.size()));
        At(root, {"payload", "crop", "frameBase64"}) = Value(JsonKind::string, PreviewBase64(jpeg));
    };
    CheckMutation(fixtures, sample, expectation, "a picture past 256 KiB",
        [&](JsonValue& root) { set_picture(root, PreviewFakeJpeg(kWpdAgentMaxFrameBytes + 1U)); });
    CheckMutation(fixtures, sample, expectation, "a picture that does not start with SOI", [&](JsonValue& root) {
        auto jpeg = PreviewFakeJpeg(64U);
        jpeg[0] = '\x00';
        set_picture(root, jpeg);
    });
    CheckMutation(fixtures, sample, expectation, "a picture that does not end with EOI", [&](JsonValue& root) {
        auto jpeg = PreviewFakeJpeg(64U);
        jpeg.back() = '\x00';
        set_picture(root, jpeg);
    });
    {
        // The picture at the largest size is read, so that the limit is a limit and not a wall below it.
        auto root = Parse(ReadFile(fixtures / sample));
        set_picture(root, PreviewFakeJpeg(kWpdAgentMaxFrameBytes));
        const auto largest = ParseWpdAgentV3Response(Write(root), expectation);
        Check(largest.ok, "a picture of 256 KiB is read", largest.violation);
    }
    for (const char* file : {"result-preview-none.response.json", "result-preview-saved.response.json", "result-preview-loading.response.json",
             "result-preview-drawing.response.json", "result-preview-drawing-again.response.json", "result-preview-shown.response.json",
             "result-preview-shown-crop.response.json", "result-preview-shown-other-serial.response.json", "result-preview-failed.response.json"}) {
        const auto sample_read = ParseWpdAgentV3Response(ReadFile(fixtures / file), expectation);
        Check(sample_read.ok, file, sample_read.violation);
        const auto* sample_payload = sample_read.ok ? std::get_if<WpdAgentV3ResultPreview>(&sample_read.response.payload) : nullptr;
        Check(sample_payload != nullptr && !PreviewWriterRefuses(*sample_payload) &&
            BuildWpdAgentV3ResultPreviewResponse(id, *sample_payload) == Compact(ReadFile(fixtures / file)), file, "the sample round trips to the same bytes");
    }
}

// The samples of the section `resultPreview` of the index (#446): the tables against the codec's, then every sample read and written back
// the way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckResultPreviewSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("resultPreview").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::ResultPreview) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::ResultPreview), "resultPreview index names");
    Check(std::ranges::equal(Strings(section.at("statuses")), kWpdAgentV3ResultPreviewStatusNames), "resultPreview index statuses");
    Check(Strings(section.at("slots")) == std::vector<std::string>{"top", "middle", "bottom"} &&
        WpdAgentV3SeamCropSlotName(PreviewSlot::Top) == "top" && WpdAgentV3SeamCropSlotName(PreviewSlot::Middle) == "middle" &&
        WpdAgentV3SeamCropSlotName(PreviewSlot::Bottom) == "bottom", "resultPreview index slots");
    const auto& limits = section.at("limits").object;
    const auto limit = [&](const char* key, std::uint64_t expected) {
        Check(limits.at(key).string == std::to_string(expected), "resultPreview index limit", key);
    };
    limit("maxCounter", kWpdAgentV3MaxCounter);
    limit("maxRevision", kWpdAgentV3MaxResultRevision);
    limit("maxRows", kWpdAgentV3MaxRows);
    limit("maxTextBytes", kWpdAgentMaxTextBytes);
    limit("maxFrameBytes", kWpdAgentMaxFrameBytes);
    limit("maxFrameDimension", kWpdAgentMaxFrameDimension);

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the part.
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U, "the preview is outside the fixed tables");
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("result-preview", 0) != 0U, "the resultPreview samples are not among the cases", item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("resultPreview") == std::string::npos && hello.find("ResultPreview") == std::string::npos, "hello does not name the preview");

    // Every result-preview file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        for (const char* key : {"request", "response"}) {
            const auto& name = item.object.at(key).string;
            if (name.starts_with("result-preview")) listed.insert(name);
            Check(fs::exists(fixtures / name), "a listed file is there", name);
        }
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("result-preview")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the result-preview files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<std::string> refused_results;
    std::set<std::string> statuses;
    std::size_t answers = 0, refusals = 0, crops = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "resultPreview sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const bool offered = fields.at("offered").boolean;
            const WpdAgentV3OptionalParts parts{.result_preview = offered};
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            const std::string result_code = fields.at("resultCode").string;
            Check(fields.at("operation").string == "resultPreview", id, "the operation of the sample");
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForResultPreview(parsed.request_id));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id, "the refusal is read: " + received.violation);
                ++refusals;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind == "accept" && parsed.request.operation == Operation::ResultPreview, id, "an accepted request is the operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            Check(received.response.success && received.response.result_code == result_code, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            ++answers;
            const auto* preview = std::get_if<WpdAgentV3ResultPreview>(&received.response.payload);
            Check(preview != nullptr && CheckWpdAgentV3ResultPreview(*preview) == nullptr, id, "the answer passes the check");
            Check(!ParseWpdAgentV3Response(answer, Expectation::ForResultAdjust(parsed.request.request_id)).ok &&
                !ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok, id, "the answer is not the answer of another operation");
            if (preview == nullptr) continue;
            statuses.insert(std::string(WpdAgentV3ResultPreviewStatusName(preview->status)));

            // A crop is there only when the preview is shown, a slot was asked for, and the number asked for is the number of the answer.
            const bool crop_due = preview->status == PreviewStatus::Shown && parsed.request.preview_slot.has_value() &&
                                  parsed.request.preview_serial == preview->preview_serial;
            Check(preview->crop.has_value() == crop_due, id, "the crop is there exactly when it is due");
            if (preview->crop.has_value()) {
                ++crops;
                Check(parsed.request.preview_slot.has_value() && preview->crop->place.slot == *parsed.request.preview_slot, id, "the crop is the crop that was asked for");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(answers == 9U && refusals == 5U && crops == 1U, "resultPreview sample counts",
        std::to_string(answers) + "/" + std::to_string(refusals) + "/" + std::to_string(crops));
    Check(statuses == std::set<std::string>{"none", "loading", "drawing", "shown", "failed"}, "every status has a sample");
    for (const char* needed : {"UnexpectedField", "InvalidFieldType", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

// The sentences of the preview of the result screen (#446), pinned as written: the Agent makes them with result_preview_text and the
// screen shows what it is given, so a change of a sentence is a change of these lines. Each is a displayed sentence of the pipe.
void CheckResultPreviewSentences() {
    using Failure = result_preview_text::Failure;
    const auto sentence = [](const std::string& actual, const std::string& expected, const char* what) {
        Check(actual == expected, "a sentence of the preview is the sentence of the document", what);
        Check(IsWpdAgentV3DisplayText(actual), "a sentence of the preview is a displayed sentence of the pipe", what);
    };
    sentence(result_preview_text::ShownText(1U),
        "下見です。まだ保存していません（出力されるのは版 1 のままです）。［作り直す］を押すと、この位置で合成を作って保存します", "shown, version 1");
    sentence(result_preview_text::ShownText(999U),
        "下見です。まだ保存していません（出力されるのは版 999 のままです）。［作り直す］を押すと、この位置で合成を作って保存します", "shown, version 999");
    sentence(result_preview_text::DrawingText(false), "下見を描いています…", "drawing");
    sentence(result_preview_text::DrawingText(true), "下見を描き直しています。いま見えているのは前の位置の下見です", "drawing again");
    sentence(result_preview_text::LoadingText(), "保存した 2 枚の写真を読み込んでいます（初めの 1 回だけ）…", "loading");
    sentence(result_preview_text::ReloadingText(), "保存した 2 枚の写真をもう一度読み込んでいます…", "reloading");
    Check(result_preview_text::ReloadingText() != result_preview_text::LoadingText(), "the sentence of a second read is not the sentence of the first read",
        "reloading");
    sentence(result_preview_text::FailureReasonText(Failure::photos_changed), "保存した写真が撮影の時と違います", "failure: photos changed");
    sentence(result_preview_text::FailureReasonText(Failure::memory), "メモリが足りません", "failure: memory");
    sentence(result_preview_text::FailureReasonText(Failure::internal), "内部のエラーです（詳細はログ）", "failure: internal");
    sentence(result_preview_text::FailedText(Failure::memory), "下見を描けませんでした（理由: メモリが足りません）。保存した合成はそのままです", "failed");
    sentence(result_preview_text::SavedText(1U), "保存した合成（版 1）のつなぎ目です", "saved, version 1");
    sentence(result_preview_text::SavedText(12U), "保存した合成（版 12）のつなぎ目です", "saved, version 12");
    sentence(result_preview_text::PhotoCorrectionMayDifferText(),
        "この位置で作り直すと写真からの直しが働くため、下見と少し違う合成になることがあります", "photo correction may differ");

    // The three reasons of a failed preview are three different words.
    std::set<std::string> reasons;
    for (const auto failure : {Failure::photos_changed, Failure::memory, Failure::internal}) reasons.insert(result_preview_text::FailureReasonText(failure));
    Check(reasons.size() == 3U, "the three reasons of a failed preview are different");

    // The steps that were pressed behind a refused one: with none dropped the sentence is the one of the refused step, else it says how many.
    LiveHandResult refused;
    refused.outcome = LiveHandOutcome::refused_zero;
    Check(result_adjust_text::StepsDroppedText(refused, 0U) == result_adjust_text::StepRefusedText(refused), "no step dropped says the sentence of the refused step");
    sentence(result_adjust_text::StepsDroppedText(refused, 0U), "動かす量が 0 です。位置は変えていません", "no step dropped");
    sentence(result_adjust_text::StepsDroppedText(refused, 3U),
        "動かす量が 0 です。位置は変えていません（続けて押した残りの 3 回は入れていません）", "three steps dropped");
    Check(result_adjust_text::StepsDroppedText(refused, 3U).starts_with(result_adjust_text::StepRefusedText(refused)), "the sentence of the refused step comes first");
}

// ---------------------------------------------------------------------------
// Whether the Agent sends nothing more to any camera (optional, #451): the operation `readSendsEnded` and its answer
// ---------------------------------------------------------------------------

constexpr WpdAgentV3OptionalParts kSendsEndedParts{.sends_ended = true};

void CheckSendsEndedOperation(const std::vector<std::string>& aliases) {
    // The names. The operation is the last of the table, outside the fixed tables: no press, and the eleven presses and the seventeen codes stay.
    Check(WpdAgentV3OperationName(Operation::ReadSendsEnded) == "readSendsEnded" &&
        WpdAgentV3OperationFromName("readSendsEnded") == Operation::ReadSendsEnded &&
        WpdAgentV3SuccessCode(Operation::ReadSendsEnded) == "SendsEnded" && kWpdAgentV3ResultSendsEnded == "SendsEnded" &&
        !WpdAgentV3OperationFromName("ReadSendsEnded") && !WpdAgentV3OperationFromName("readsendsended") &&
        !WpdAgentV3OperationFromName("sendsEnded"), "the names of the operation and of its answer");
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames[15] == "readSendsEnded" &&
        kWpdAgentV3OperationNames[16] == "compositeOverlap" &&
        static_cast<std::size_t>(Operation::ReadSendsEnded) == static_cast<std::size_t>(Operation::ResultPreview) + 1U,
        "the new operation follows resultPreview and the others keep their numbers");
    Check(kWpdAgentV3Presses.size() == 11U && kWpdAgentV3PressNames.size() == 11U && kWpdAgentV3PressCodeNames.size() == 17U,
        "the read is outside the fixed tables");
    for (std::size_t index = 0; index < kWpdAgentV3OperationNames.size(); ++index) {
        if (static_cast<Operation>(index) == Operation::ReadSendsEnded) continue;
        Check(WpdAgentV3SuccessCode(static_cast<Operation>(index)) != WpdAgentV3SuccessCode(Operation::ReadSendsEnded),
            "the answer has a name of its own", kWpdAgentV3OperationNames[index]);
    }

    // The operation takes no field and is opened by its own part only.
    const std::string id = "wd-8701";
    const auto request = RecalOperationRequest("readSendsEnded", "{}", id);
    const auto read = ParseWpdAgentV3Request(request, aliases, false, false, false, kSendsEndedParts);
    Check(read.ok && read.request.operation == Operation::ReadSendsEnded && read.request.request_id == id &&
        BuildWpdAgentV3Request(read.request) == request, "the operation is read and round trips to the same bytes");
    const auto none = ParseWpdAgentV3Request(request, aliases);
    Check(!none.ok && none.rejection == Rejection::UnsupportedOperation && none.request_id == id,
        "an Agent without the read does not know the operation");
    Check(!ParseWpdAgentV3Request(request, aliases, true, true, true).ok, "the three flags do not open the operation");
    for (const WpdAgentV3OptionalParts& other : {WpdAgentV3OptionalParts{.af_area = true}, WpdAgentV3OptionalParts{.calibration = true},
             WpdAgentV3OptionalParts{.one_camera_capture = true}, WpdAgentV3OptionalParts{.af_area_joined = true},
             WpdAgentV3OptionalParts{.af_area_marks = true}, WpdAgentV3OptionalParts{.result_adjust = true},
             WpdAgentV3OptionalParts{.result_preview = true}, WpdAgentV3OptionalParts{.result_dismiss = true}}) {
        const auto wrong = ParseWpdAgentV3Request(request, aliases, true, true, true, other);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "another part does not open the operation");
    }
    // The part opens nothing else: not the operations of the other parts, and none of their presses.
    for (const std::string_view other : {"afArea", "afAreaJoined", "afAreaMarks", "calibration", "oneCameraCapture", "resultAdjust",
             "resultPreview"}) {
        const auto wrong = ParseWpdAgentV3Request(RecalOperationRequest(other, "{}", id), aliases, false, false, false, kSendsEndedParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnsupportedOperation, "the part does not open another operation", other);
    }
    const std::string press_id = PressId(92);
    for (const auto& [name, fields] : {std::pair<std::string_view, std::string>{"MoveAfArea", AfFields()},
             std::pair<std::string_view, std::string>{"MoveAfAreaJoined", JoinedFields()},
             std::pair<std::string_view, std::string>{"FocusAfterJoinedMove", std::string()}}) {
        const auto wrong = ParseWpdAgentV3Request(RecalPressRequest(name, press_id, fields), aliases, false, false, false, kSendsEndedParts);
        Check(!wrong.ok && wrong.rejection == Rejection::UnknownPress, "the part opens no press", name);
    }
    // The other operations are read as before when the part is offered.
    Check(ParseWpdAgentV3Request(RecalOperationRequest("state", "{}", id), aliases, false, false, false, kSendsEndedParts).ok,
        "the part changes no other operation");
    const auto selector = ParseWpdAgentV3Request(RecalOperationRequest("readSendsEnded", "{\"cameraAlias\":\"CAM-A\"}", id), aliases,
        false, false, false, kSendsEndedParts);
    Check(!selector.ok && selector.rejection == Rejection::UnexpectedField, "a camera selector is refused");
    const auto flag = ParseWpdAgentV3Request(RecalOperationRequest("readSendsEnded", "{\"ended\":true}", id), aliases, false, false, false,
        kSendsEndedParts);
    Check(!flag.ok && flag.rejection == Rejection::UnexpectedField, "a field that is the answer's is refused");

    // The writer of the request refuses a request id of the wrong shape.
    WpdAgentV3Request built;
    built.request_id = "bad id";
    built.operation = Operation::ReadSendsEnded;
    Check(CalThrows([&] { static_cast<void>(BuildWpdAgentV3Request(built)); }), "a request id of the wrong shape is not written");
}

void CheckSendsEndedAnswer() {
    const std::string id = "wd-8701";
    const auto expectation = Expectation::ForSendsEnded(id);

    // Both values are written, read and written back to the same bytes, and nothing else is in the payload.
    for (const bool ended : {true, false}) {
        const auto bytes = BuildWpdAgentV3SendsEndedResponse(id, WpdAgentV3SendsEnded{ended});
        const auto read = ParseWpdAgentV3Response(bytes, expectation);
        Check(read.ok && read.response.success && read.response.result_code == "SendsEnded", "a sendsEnded answer is read", read.violation);
        if (read.ok) {
            const auto* payload = std::get_if<WpdAgentV3SendsEnded>(&read.response.payload);
            Check(payload != nullptr && payload->ended == ended, "the answer is read as it was written");
            Check(Rewrite(read.response, expectation, {}) == bytes, "a sendsEnded answer round trips to the same bytes");
        }
        Check(bytes.find(ended ? "\"payload\":{\"ended\":true}}" : "\"payload\":{\"ended\":false}}") != std::string::npos,
            "the answer carries the one field and nothing else");
        Check(!ParseWpdAgentV3Response(bytes, Expectation::ForSeamView(id)).ok &&
            !ParseWpdAgentV3Response(bytes, Expectation::ForResultPreview(id)).ok &&
            !ParseWpdAgentV3Response(bytes, Expectation::ForCompositeFrame(id)).ok, "the answer is not the answer of another operation");
        Check(!ParseWpdAgentV3Response(bytes, Expectation::ForSendsEnded("wd-8702")).ok, "an answer for another request id is refused");
    }
    Check(!ParseWpdAgentV3Response(BuildWpdAgentV3ResultPreviewResponse(id, WpdAgentV3ResultPreview{}), expectation).ok,
        "the answer of another operation is not the answer of this one");
    Check(CalThrows([] { static_cast<void>(BuildWpdAgentV3SendsEndedResponse("bad id", WpdAgentV3SendsEnded{true})); }),
        "a request id of the wrong shape is not written");

    // The reader does not trust the writer: breaks written by hand are violations, one by one.
    const auto bytes = BuildWpdAgentV3SendsEndedResponse(id, WpdAgentV3SendsEnded{true});
    const std::vector<std::pair<std::string, std::string>> by_hand{
        {"an unknown field next to ended", AfBreak(bytes, "\"ended\"", "\"extra\":1,\"ended\"")},
        {"a state field next to ended", AfBreak(bytes, "\"ended\":true", "\"ended\":true,\"state\":\"ended\"")},
        {"the field missing", AfBreak(bytes, "\"ended\":true", "")},
        {"another name", AfBreak(bytes, "\"ended\"", "\"Ended\"")},
        {"a string", AfBreak(bytes, "\"ended\":true", "\"ended\":\"true\"")},
        {"a number", AfBreak(bytes, "\"ended\":true", "\"ended\":1")},
        {"null", AfBreak(bytes, "\"ended\":true", "\"ended\":null")},
        {"a list", AfBreak(bytes, "\"ended\":true", "\"ended\":[true]")},
        {"an object", AfBreak(bytes, "\"ended\":true", "\"ended\":{\"ended\":true}")},
        {"a payload that is a list", AfBreak(bytes, "{\"ended\":true}", "[true]")},
        {"a result code of another operation", AfBreak(bytes, "\"SendsEnded\"", "\"AfAreaMarks\"")},
    };
    for (const auto& [name, text] : by_hand) {
        Check(!ParseWpdAgentV3Response(text, expectation).ok, "the reader refuses", name);
    }

    // A refusal of the operation: the codes of the form of a request, UnsupportedOperation and AgentFailure. The operation has no press
    // and no camera, so a refusal of a press, of a camera or of another operation is not its own.
    for (const auto code : {Rejection::RequestTooLarge, Rejection::MalformedEnvelope, Rejection::UnexpectedField,
             Rejection::InvalidFieldType, Rejection::WpdDualProtocolRequired, Rejection::InvalidRequestId,
             Rejection::UnsupportedOperation, Rejection::AgentFailure}) {
        const auto refusal = ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation);
        Check(refusal.ok && !refusal.response.success && refusal.response.result_code == WpdAgentV3RejectionCode(code),
            "a refusal of the form of the request is read", WpdAgentV3RejectionCode(code));
    }
    for (const auto code : {Rejection::UnknownPress, Rejection::InvalidPressId, Rejection::PressAlreadySeen, Rejection::PressIdTableFull,
             Rejection::UnknownCameraAlias, Rejection::LiveViewFrameUnavailable, Rejection::CompositeFrameUnavailable}) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3Rejection(code, id), expectation).ok, "a refusal of another operation is refused",
            WpdAgentV3RejectionCode(code));
    }
    for (const auto code : WpdAgentV3PressCodesOf(Press::MoveAfAreaJoined)) {
        Check(!ParseWpdAgentV3Response(BuildWpdAgentV3PressNotAllowed(id, Press::MoveAfAreaJoined, code), expectation).ok,
            "a refusal of a press is refused", "PressNotAllowed");
    }
}

// The samples of the section `sendsEnded` of the index (#451): the names against the codec's, then every sample read and written back the
// way the Agent and the client do. They are not among the cases, so that the counts and the fixed tables of v3 stay as they were.
void CheckSendsEndedSamples(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& section = index.object.at("sendsEnded").object;
    Check(section.at("operation").string == WpdAgentV3OperationName(Operation::ReadSendsEnded) &&
        section.at("resultCode").string == WpdAgentV3SuccessCode(Operation::ReadSendsEnded), "sendsEnded index names");

    // The fixed tables and the counts of the cases are the ones before, and hello does not name the read.
    for (const auto& item : index.object.at("cases").array) {
        Check(item.object.at("id").string.rfind("sends-ended", 0) != 0U, "the sendsEnded samples are not among the cases", item.object.at("id").string);
    }
    const auto hello = ReadFile(fixtures / "hello.response.json");
    Check(hello.find("SendsEnded") == std::string::npos && hello.find("sendsEnded") == std::string::npos, "hello does not name the read");

    // Every sends-ended file of the folder is listed once, and every listed file is there.
    std::set<std::string> listed;
    for (const auto& item : section.at("cases").array) {
        for (const char* key : {"request", "response"}) {
            const auto& name = item.object.at(key).string;
            listed.insert(name);
            Check(fs::exists(fixtures / name), "a listed file is there", name);
        }
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const auto name = file.path().filename().string();
        if (name.starts_with("sends-ended")) in_folder.insert(name);
    }
    Check(listed == in_folder, "the sends-ended files of the folder are the files of the section", std::to_string(listed.size()) + " listed, " +
        std::to_string(in_folder.size()) + " in the folder");

    std::set<std::string> ids;
    std::set<bool> ended_values;
    std::set<std::string> refused_results;
    std::size_t answers = 0, refusals = 0, violations = 0;
    for (const auto& item : section.at("cases").array) {
        const auto& fields = item.object;
        const auto& id = fields.at("id").string;
        try {
            Check(ids.insert(id).second, "sendsEnded sample id is unique", id);
            const auto& kind = fields.at("kind").string;
            const WpdAgentV3OptionalParts parts{.sends_ended = fields.at("offered").boolean};
            const auto request = ReadFile(fixtures / fields.at("request").string);
            const auto answer = ReadFile(fixtures / fields.at("response").string);
            const auto compact_answer = Compact(answer);
            const std::string result_code = fields.at("resultCode").string;
            Check(fields.at("operation").string == "readSendsEnded", id, "the sample is of the operation");
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            Check((kind == "violation") == (id.find("violation") != std::string::npos), id, "the id says violation exactly for a violation");
            const auto parsed = ParseWpdAgentV3Request(request, aliases, false, false, false, parts);

            if (!parsed.ok) {
                // A request the Agent refuses by its form: the refusal is the one of the sample, in the bytes the Agent writes it.
                Check(kind == "refuse", id, "an accepted request is read");
                Check(WpdAgentV3RejectionCode(parsed.rejection) == result_code, id, "the refusal of the request");
                Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                const auto received = ParseWpdAgentV3Response(answer, Expectation::ForSendsEnded(parsed.request_id));
                Check(received.ok && !received.response.success && received.response.result_code == result_code, id,
                    "the refusal is read: " + received.violation);
                ++refusals;
                refused_results.insert(result_code);
                continue;
            }

            Check(kind == "accept" || kind == "violation", id, "a refused request is refused by its form");
            Check(parsed.request.operation == Operation::ReadSendsEnded, id, "request operation");
            Check(BuildWpdAgentV3Request(parsed.request) == Compact(request), id, "request byte round trip");
            const auto expectation = Expect(parsed.request, aliases);
            const auto received = ParseWpdAgentV3Response(answer, expectation);
            if (kind == "violation") {
                Check(!received.ok, id, "the reader refuses the answer");
                ++violations;
                continue;
            }
            Check(received.ok, id, received.violation);
            if (!received.ok) continue;
            ++answers;
            Check(received.response.success && received.response.result_code == result_code, id, "response code");
            Check(Rewrite(received.response, expectation, aliases) == compact_answer, id, "response byte round trip");
            const auto* payload = std::get_if<WpdAgentV3SendsEnded>(&received.response.payload);
            Check(payload != nullptr && payload->ended == fields.at("ended").boolean, id, "the answer says what the sample says");
            if (payload != nullptr) ended_values.insert(payload->ended);
            Check(!ParseWpdAgentV3Response(answer, Expectation::ForSeamView(parsed.request.request_id)).ok &&
                !ParseWpdAgentV3Response(answer, Expectation::ForResultPreview(parsed.request.request_id)).ok, id,
                "the answer is not the answer of another operation");
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(answers == 2U && refusals == 2U && violations == 4U, "sendsEnded sample counts",
        std::to_string(answers) + "/" + std::to_string(refusals) + "/" + std::to_string(violations));
    Check(ended_values == std::set<bool>{true, false}, "the answer is true in one sample and false in another");
    for (const char* needed : {"UnexpectedField", "UnsupportedOperation"}) {
        Check(refused_results.contains(needed), "a refusal of every kind has a sample", needed);
    }
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: protocol_v3_tests <v3 fixtures> <v2 fixtures>\n";
        return 2;
    }
    try {
        const fs::path fixtures(argv[1]);
        const auto index = Parse(ReadFile(fixtures / "index.json"));
        const auto aliases = Strings(index.object.at("registeredAliases"));
        CheckIndex(index, fixtures);
        CheckWarningCodes();
        CheckCases(index, fixtures, aliases);
        CheckVersions(index, fixtures, fs::path(argv[2]), aliases);
        CheckClientValidation(fixtures, aliases);
        CheckPressLedger(aliases);
        CheckFocusPressLedger(aliases);
        CheckRecordingDestinationPreparation(aliases);
        CheckCameraSettings(index, fixtures, aliases);
        CheckSeamView(index, fixtures, aliases);
        CheckOptionalPartsFrame(aliases);
        CheckRecalibrationLedger(aliases);
        CheckRecalibrationPress(aliases);
        CheckCalibrationAnswer();
        CheckCalibrationSamples(index, fixtures, aliases);
        CheckAfAreaPress(aliases);
        CheckAfAreaAnswer(aliases);
        CheckAfAreaSamples(index, fixtures, aliases);
        CheckAfAreaJoinedPress(aliases);
        CheckAfAreaJoinedAnswer(aliases);
        CheckAfAreaJoinedSamples(index, fixtures, aliases);
        CheckAfAreaMarksOperation(aliases);
        CheckAfAreaMarksAnswer(aliases);
        CheckAfAreaMarksSamples(index, fixtures, aliases);
        CheckOneCameraPress(aliases);
        CheckOneCameraAnswer(aliases);
        CheckOneCameraResult(fixtures, aliases);
        CheckOneCameraSamples(index, fixtures, aliases);
        CheckResultAdjustPress(aliases);
        CheckResultAdjustAnswer(fixtures, aliases);
        CheckResultRevision(fixtures, aliases);
        CheckResultAdjustSamples(index, fixtures, aliases);
        CheckResultAdjustSentences();
        CheckResultDismissPress(fixtures, aliases);
        CheckResultDismissSamples(index, fixtures, aliases);
        CheckLiveRowSamples(index, fixtures, aliases);
        CheckPositionRowSamples(index, fixtures, aliases);
        CheckResultPreviewOperation(aliases);
        CheckResultPreviewAnswer(fixtures, aliases);
        CheckResultPreviewSamples(index, fixtures, aliases);
        CheckResultPreviewSentences();
        CheckSendsEndedOperation(aliases);
        CheckSendsEndedAnswer();
        CheckSendsEndedSamples(index, fixtures, aliases);
        CheckCompositeOverlapOperation(aliases);
        CheckCompositeOverlapAnswer(fixtures, aliases);
        CheckCompositeOverlapSamples(index, fixtures, aliases);
        CheckResultOriginalsOperation(aliases);
        ResultOriginalsAnswerRules(aliases);
        ResultOriginalsOfFollowsTheResult(aliases);
        OperationNamesKeepTheirPlaces(fixtures, aliases);
        CheckResultOriginalsSamples(index, fixtures, aliases);
    } catch (const std::exception& error) {
        Check(false, "unexpected exception", error.what());
    }
    std::cout << "checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
