#include "a0/phase0/experimental/wpd_camera_agent_protocol_v4.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_press_judge.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v4_response_reader.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
using Expectation = WpdAgentV4ResponseExpectation;
using Verdict = WpdAgentV4ReaderVerdict;
using Operation = WpdAgentV4Operation;
using Press = WpdAgentV4Press;
using Rejection = WpdAgentV4Rejection;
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

// The tables of the index are the tables of the codec: the same names in the same order, and the same limits.
void CheckIndex(const JsonValue& index, const fs::path& fixtures) {
    const auto& fields = index.object;
    Check(fields.at("schemaVersion").string == kWpdAgentV4SchemaVersion, "index schema version");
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
        std::pair<std::string_view, std::size_t>{"maxCompositeRows", kWpdAgentV4MaxRows},
        std::pair<std::string_view, std::size_t>{"maxCameras", kWpdAgentMaxCameras},
        std::pair<std::string_view, std::size_t>{"maxHolds", kWpdAgentV3MaxHolds},
        std::pair<std::string_view, std::size_t>{"maxImages", kWpdAgentV3MaxImages},
        std::pair<std::string_view, std::size_t>{"maxWarnings", kWpdAgentV4MaxWarnings},
        std::pair<std::string_view, std::size_t>{"holdSerialBits", kWpdAgentV3HoldSerialBits},
        std::pair<std::string_view, std::size_t>{"maxCalibrationRows", kWpdAgentV4MaxCalibrationRows},
        std::pair<std::string_view, std::size_t>{"maxCalibrationChoices", kWpdAgentV4MaxCalibrationChoices},
        std::pair<std::string_view, std::size_t>{"maxOutcomeImages", kWpdAgentV4MaxOutcomeImages},
        std::pair<std::string_view, std::size_t>{"maxPressRefusals", kWpdAgentV4MaxPressRefusals},
        std::pair<std::string_view, std::size_t>{"maxPresses", kWpdAgentV4MaxPresses},
        std::pair<std::string_view, std::size_t>{"maxCounter", kWpdAgentV4MaxCounter},
    };
    for (const auto& [key, limit] : limits) {
        Check(fields.at("limits").object.at(std::string(key)).string == std::to_string(limit), "index limit", key);
    }
    Check(fields.at("limits").object.size() == limits.size(), "index limits are all checked");

    const auto names = [&](const char* field, const auto& expected) {
        const auto actual = Strings(fields.at(field));
        Check(std::ranges::equal(actual, expected), "index names/order", field);
    };
    names("presses", kWpdAgentV4PressNames);
    names("pressNotAllowedCodes", kWpdAgentV4PressCodeNames);
    names("holdKinds", kWpdAgentV3HoldKindNames);
    names("holdCauses", kWpdAgentV3HoldCauseNames);
    names("placementSources", kWpdAgentV3PlacementSourceNames);
    names("captureStatuses", kWpdAgentV3CaptureStatusNames);
    names("capturePurposes", kWpdAgentV4CapturePurposeNames);
    names("resultKinds", kWpdAgentV3ResultKindNames);
    names("cameraSides", kWpdAgentV3CameraSideNames);
    names("choices", kWpdAgentV3ChoiceNames);
    names("warningCodes", kWpdAgentV3WarningCodeNames);
    names("photoCorrectionCodes", kWpdAgentV3PhotoCorrectionNames);
    names("settingsStatuses", kWpdAgentV3SettingsStatusNames);
    names("photoTiltStates", kWpdAgentV3PhotoTiltStateNames);
    names("photoTiltFigures", kWpdAgentV3PhotoTiltFigureNames);
    names("calibrationPhases", kWpdAgentV4CalibrationPhaseNames);
    names("calibrationChoiceActions", kWpdAgentV4CalibrationActionNames);
    names("calibrationShots", kWpdAgentV4ShotNames);
    names("calibrationDecisions", kWpdAgentV4DecisionNames);
    names("outcomeVerdicts", kWpdAgentV4VerdictNames);
    names("unverifiedKinds", kWpdAgentV4UnverifiedKindNames);
    names("outcomeImageParts", kWpdAgentV4ImagePartNames);
    names("inForceMarks", kWpdAgentV4MarkNames);
    names("readerVerdicts", std::array{WpdAgentV4ReaderVerdictName(Verdict::VersionMismatch),
                                       WpdAgentV4ReaderVerdictName(Verdict::Invalid)});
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

    // The row kinds that the document names are kinds that a row may have.
    for (const auto& kind : Strings(fields.at("calibrationRowKinds"))) {
        Check(IsWpdAgentV2RowKind(kind), "a named row kind has the form of a row kind", kind);
    }

    Check(fields.at("pressCodes").object.size() == kWpdAgentV4Presses.size(), "index per-press table size");
    for (const auto press : kWpdAgentV4Presses) {
        const std::string name(WpdAgentV4PressName(press));
        const auto known = Strings(fields.at("pressCodes").object.at(name));
        const auto codes = WpdAgentV4PressCodesOf(press);
        Check(known.size() == codes.size(), "index code count", name);
        for (std::size_t i = 0; i < known.size() && i < codes.size(); ++i) {
            Check(known[i] == WpdAgentV4PressCodeName(codes[i]), "index per-press code/order", name);
        }
    }

    const auto listed = Parse(ReadFile(fixtures / fields.at("refusalDetails").string));
    const auto& entries = listed.object.at("refusals").array;
    Check(entries.size() == kWpdAgentV2Rejections.size(), "fixed refusal table size");
    for (std::size_t i = 0; i < entries.size() && i < kWpdAgentV2Rejections.size(); ++i) {
        const auto& code = entries[i].object.at("code").string;
        const auto rejection = WpdAgentV4RejectionFromCode(code);
        Check(code == kWpdAgentV2Rejections[i].code && rejection &&
            WpdAgentV4RejectionDetail(*rejection) == entries[i].object.at("detail").string, "fixed refusal table", code);
    }
}

// What the tables of the codec say by themselves: the 25 warning codes of v3 are the ones v4 carries, the first
// seven presses and the first 15 codes are those of v3 in their places, and every name reads back.
void CheckTables() {
    Check(kWpdAgentV4MaxWarnings == 25U && kWpdAgentV3WarningCodeNames.size() == kWpdAgentV4MaxWarnings,
        "the limit of warnings is the number of the 25 codes of v3");
    Check(kWpdAgentV4Presses.size() == 12U && kWpdAgentV4PressNames.size() == 12U, "twelve presses");
    for (std::size_t i = 0; i < kWpdAgentV3PressNames.size(); ++i) {
        Check(kWpdAgentV4PressNames[i] == kWpdAgentV3PressNames[i] &&
            static_cast<std::size_t>(kWpdAgentV4Presses[i]) == i, "a press of v3 keeps its place", kWpdAgentV3PressNames[i]);
    }
    Check(kWpdAgentV4PressCodeNames.size() == 26U, "26 codes of PressNotAllowed");
    for (std::size_t i = 0; i < kWpdAgentV3PressCodeNames.size(); ++i) {
        Check(kWpdAgentV4PressCodeNames[i] == kWpdAgentV3PressCodeNames[i], "a code of v3 keeps its place",
            kWpdAgentV3PressCodeNames[i]);
    }
    std::set<std::string_view> seen;
    for (std::size_t i = 0; i < kWpdAgentV4PressCodeNames.size(); ++i) {
        const auto code = static_cast<WpdAgentV4PressCode>(i);
        const auto name = WpdAgentV4PressCodeName(code);
        Check(!name.empty() && WpdAgentV4PressCodeFromName(name) == code && seen.insert(name).second,
            "a refusal code has its own spelling that reads back", name);
    }
    Check(WpdAgentV4PressCodeName(static_cast<WpdAgentV4PressCode>(26)).empty() &&
        !WpdAgentV4PressCodeFromName("Calibrating") && !WpdAgentV4PressCodeFromName("rollback"),
        "no code past the last, and a spelling is exact");
    // Every code of a press is a code of the table, and the five presses of the calibration have codes of their own.
    for (const auto press : kWpdAgentV4Presses) {
        for (const auto code : WpdAgentV4PressCodesOf(press)) {
            Check(IsWpdAgentV4PressCodeOf(press, code) && static_cast<std::size_t>(code) < 26U,
                "a code of a press is a code of the table", WpdAgentV4PressName(press));
        }
        Check(WpdAgentV4PressCodesOf(press).front() == WpdAgentV4PressCode::CaptureRunning ||
            press == Press::StopLive, "captureRunning comes first for every press but StopLive",
            WpdAgentV4PressName(press));
    }
    Check(!IsWpdAgentV4PressCodeOf(Press::RecalibrationLeave, WpdAgentV4PressCode::Busy) &&
        IsWpdAgentV4PressCodeOf(Press::RecalibrationOpen, WpdAgentV4PressCode::Busy), "busy is a code of the opening press only");
    Check(WpdAgentV4ShotFromName("mat") == WpdAgentV4Shot::Mat && !WpdAgentV4ShotFromName("Mat") &&
        !WpdAgentV4DecisionFromName("rollback") && WpdAgentV4DecisionFromName("quit") == WpdAgentV4Decision::Quit,
        "the values of a shot and of a decision are exact");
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
    constexpr std::array<std::string_view, 10> text_keys{
        "text", "accept", "cancel", "action", "position", "reason", "detail", "failureText", "label", "chip"};
    if (std::ranges::find(text_keys, key) == text_keys.end()) return true;
    // The "action" of a choice is a name and not a sentence, so it cannot hold anything that this looks for.
    static const std::regex forbidden(
        R"([[:alpha:]]:[\\/]|\\|/users/|desktop-|usb#vid_|serial|[[:xdigit:]]{32,}|[0-9]{4}[-/][0-9]{1,2}[-/][0-9]{1,2}|[0-9]:[0-9]{2}|run-[0-9]+-[0-9]+)",
        std::regex::icase);
    return !std::regex_search(value.string, forbidden);
}

Expectation Expect(const WpdAgentV4Request& request, const std::vector<std::string>& aliases) {
    switch (request.operation) {
    case Operation::Hello: return Expectation::ForFirstHello(request.request_id);
    case Operation::State: return Expectation::ForState(request.request_id, aliases);
    case Operation::Press: return Expectation::ForPress(request.request_id, WpdAgentV4PressPayloadOf(request));
    case Operation::Frame: return Expectation::ForFrame(request.request_id, request.camera_alias, aliases);
    case Operation::CompositeFrame: return Expectation::ForCompositeFrame(request.request_id);
    }
    throw std::logic_error("unknown fixture operation");
}

std::string Rewrite(const WpdAgentV4Response& response, const Expectation& expect, const std::vector<std::string>& aliases) {
    if (!response.success) {
        const auto& payload = std::get<WpdAgentV4RefusalPayload>(response.payload);
        if (payload.code) {
            return BuildWpdAgentV4PressNotAllowed(response.request_id, expect.refused_press.value(), *payload.code);
        }
        return BuildWpdAgentV4Rejection(WpdAgentV4RejectionFromCode(response.result_code).value(), response.request_id);
    }
    if (const auto* hello = std::get_if<WpdAgentV4HelloPayload>(&response.payload)) {
        return BuildWpdAgentV4HelloResponse(response.request_id, *hello);
    }
    if (const auto* state = std::get_if<WpdAgentV4StatePayload>(&response.payload)) {
        return BuildWpdAgentV4StateResponse(response.request_id, *state, aliases);
    }
    if (const auto* press = std::get_if<WpdAgentV4PressPayload>(&response.payload)) {
        return BuildWpdAgentV4PressResponse(response.request_id, *press);
    }
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&response.payload)) {
        return BuildWpdAgentV4FrameResponse(response.request_id, frame->camera_alias, frame->frame_number,
            frame->width, frame->height, frame->jpeg);
    }
    const auto& frame = std::get<WpdAgentV2CompositeFramePayload>(response.payload);
    return BuildWpdAgentV4CompositeFrameResponse(response.request_id, frame.frame_number, frame.placement_serial,
        frame.width, frame.height, frame.jpeg);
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

// The code that a case of the samples refuses its press with (empty: the press is accepted, or refused with another answer).
std::optional<WpdAgentV4PressCode> CodeOfCase(const JsonValue& item, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto request = ParseWpdAgentV4Request(ReadRequest(item, fixtures), aliases);
    if (!request.ok) throw std::logic_error("fixture press cannot be read");
    const auto answer = ParseWpdAgentV4Response(ReadFile(fixtures / item.object.at("response").string), Expect(request.request, aliases));
    if (!answer.ok) throw std::logic_error("fixture answer cannot be read");
    if (const auto* refusal = std::get_if<WpdAgentV4RefusalPayload>(&answer.response.payload)) return refusal->code;
    return std::nullopt;
}

std::string JudgeAs(const WpdAgentV4Request& request, WpdAgentV4PressLedger& ledger, const std::vector<std::string>& aliases,
    std::optional<WpdAgentV4PressCode> code) {
    const auto judgment = WpdAgentV4JudgePress(request, ledger, aliases, [&] { return code; });
    return BuildWpdAgentV4PressAnswer(request, judgment);
}

const JsonValue& CaseOf(const JsonValue& index, std::string_view id) {
    for (const auto& item : index.object.at("cases").array) {
        if (item.object.at("id").string == id) return item;
    }
    throw std::logic_error("unknown fixture case " + std::string(id));
}

// Every case: the request is read and written back to the same bytes, the answer is read with the verdict the case
// names and written back to the same bytes, a refusal that is not a decision of the session is the one the codec
// writes for the request, and each of the 12 presses, the 26 codes and the 29 checks of the client is met.
void CheckCases(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto& cases = index.object.at("cases").array;
    std::set<std::string> ids;
    std::set<std::string> accepted_presses;
    std::set<std::string> refused_codes;
    std::set<int> violated;
    std::size_t accepts = 0;
    std::size_t refusals = 0;
    std::size_t mismatches = 0;
    std::size_t invalids = 0;
    for (const auto& test : cases) {
        const auto& fields = test.object;
        const auto& id = fields.at("id").string;
        Check(ids.insert(id).second, "fixture id is unique", id);
        try {
            const auto& kind = fields.at("kind").string;
            const std::string request = ReadRequest(test, fixtures);
            const auto parsed = ParseWpdAgentV4Request(request, aliases);
            const std::string answer = ReadFile(fixtures / fields.at("response").string);
            Check(FixtureTextIsClean(Parse(request)), id, "request fixture text");
            Check(FixtureTextIsClean(Parse(answer)), id, "response fixture text");
            const auto expectation = parsed.ok ? Expect(parsed.request, aliases) : Expectation::ForRefusal(parsed.request_id);
            const auto received = ParseWpdAgentV4Response(answer, expectation);
            if (kind == "reader") {
                const auto& named = fields.at("readerVerdict").string;
                Check(parsed.ok && !received.ok && WpdAgentV4ReaderVerdictName(received.verdict) == named, id,
                    "reader verdict");
                if (named == "versionMismatch") {
                    ++mismatches;
                } else {
                    ++invalids;
                    Check(!received.violation.empty(), id, "an invalid answer names the rule it broke");
                    if (const auto number = fields.find("violates"); number != fields.end()) {
                        violated.insert(std::stoi(number->second.string));
                    }
                }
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
            if (const auto* refusal = std::get_if<WpdAgentV4RefusalPayload>(&received.response.payload);
                refusal != nullptr && refusal->code.has_value()) {
                refused_codes.insert(std::string(WpdAgentV4PressCodeName(*refusal->code)));
            }
            if (!parsed.ok) {
                Check(!accepts_case, id, "accepted request must parse");
                Check(BuildWpdAgentV4Rejection(parsed.rejection, parsed.request_id) == compact_answer, id, "rejection bytes");
                continue;
            }

            Check(WpdAgentV2OperationName(parsed.request.operation) == fields.at("operation").string, id, "request operation");
            Check(BuildWpdAgentV4Request(parsed.request) == Compact(request), id, "request byte round trip");
            if (accepts_case && parsed.request.operation == Operation::Press) {
                accepted_presses.insert(std::string(WpdAgentV4PressName(parsed.request.press)));
            }
            if (parsed.request.operation == Operation::Press) {
                // The judgement of the press writes the answer of the sample: the ledger (with the cases that came first), the order of the
                // checks and the code that the sample says the session gave.
                WpdAgentV4PressLedger ledger;
                if (const auto after = fields.find("after"); after != fields.end()) {
                    for (const auto& predecessor : Strings(after->second)) {
                        const JsonValue& before = CaseOf(index, predecessor);
                        const auto prior = ParseWpdAgentV4Request(ReadRequest(before, fixtures), aliases);
                        if (!prior.ok) throw std::logic_error("fixture predecessor cannot be read");
                        Check(JudgeAs(prior.request, ledger, aliases, CodeOfCase(before, fixtures, aliases)) ==
                                  Compact(ReadFile(fixtures / before.object.at("response").string)),
                            id, "predecessor judgment");
                    }
                }
                Check(JudgeAs(parsed.request, ledger, aliases, CodeOfCase(test, fixtures, aliases)) == compact_answer, id,
                    "press judgment bytes");
            }
        } catch (const std::exception& error) {
            Check(false, id, error.what());
        }
    }
    Check(accepts > 0 && refusals > 0, "the samples hold accepted and refused cases");
    Check(mismatches == 2 && invalids > 0, "two version mismatches, and the rest of the readers' cases are invalid");
    for (const auto press : kWpdAgentV4Presses) {
        Check(accepted_presses.contains(std::string(WpdAgentV4PressName(press))), "a sample accepts the press",
            WpdAgentV4PressName(press));
    }
    for (const auto name : kWpdAgentV4PressCodeNames) {
        Check(refused_codes.contains(std::string(name)), "a sample refuses with the code", name);
    }
    // Checks 3, 4 and 15 to 26 are each broken by a sample (the others are broken below, one place at a time).
    std::set<int> expected_checks{3, 4};
    for (int number = 15; number <= 26; ++number) expected_checks.insert(number);
    Check(violated == expected_checks, "the invalid samples break checks 3, 4 and 15 to 26 and no other");
}

void CheckVersions(const JsonValue& index, const fs::path& fixtures, const fs::path& v3_fixtures,
    const std::vector<std::string>& aliases) {
    const auto& cases = index.object.at("v3Codec").object.at("cases").array;
    Check(cases.size() == 1, "v3 codec fixture count");
    for (const auto& item : cases) {
        const auto& fields = item.object;
        const auto request = ReadRequest(item, fixtures);
        const auto older = ParseWpdAgentV3Request(request, aliases);
        Check(!older.ok && WpdAgentV3RejectionCode(older.rejection) == fields.at("resultCode").string,
            "v3 codec refuses v4 request");
        const auto expected = Compact(ReadFile(fixtures / fields.at("response").string));
        Check(BuildWpdAgentV3Rejection(older.rejection, older.request_id) == expected, "v3 rejection fixture bytes");
    }
    // A v4 request of every kind is refused by the v3 codec, and a v3 request of every kind by the v4 codec.
    for (const auto& item : index.object.at("cases").array) {
        if (item.object.at("operation").string == "hello" || item.object.at("kind").string == "reader") continue;
        const auto parsed = ParseWpdAgentV4Request(ReadRequest(item, fixtures), aliases);
        if (!parsed.ok) continue;
        Check(!ParseWpdAgentV3Request(BuildWpdAgentV4Request(parsed.request), aliases).ok,
            "the v3 codec refuses a request of v4", item.object.at("id").string);
    }
    for (const char* file : {"hello.request.json", "state.request.json", "press-start.request.json",
                             "composite-frame.request.json"}) {
        const auto old_request = ParseWpdAgentV4Request(ReadFile(v3_fixtures / file), aliases);
        Check(!old_request.ok && old_request.rejection == Rejection::WpdDualProtocolRequired, "v4 codec refuses v3 request", file);
    }
}

// The verdicts of the first hello: what is a version mismatch, and what is not.
void CheckFirstHelloVerdicts(const JsonValue& index, const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto first = Expectation::ForFirstHello("wd-0001");
    const auto later = Expectation::ForHello("wd-0001", aliases);
    const auto verdict_of = [](const std::string& text, const Expectation& expect) {
        return ParseWpdAgentV4Response(text, expect).verdict;
    };
    const auto changed = [&](const char* file, auto change) {
        JsonValue root = Parse(ReadFile(fixtures / file));
        change(root);
        return Write(root);
    };

    // The stage of another version, in the v4 envelope.
    const std::string other_stage = ReadFile(fixtures / "hello-stage-3-in-v4-envelope.response.json");
    Check(verdict_of(other_stage, first) == Verdict::VersionMismatch, "a hello of stage 3 is a version mismatch");
    Check(verdict_of(other_stage, later) == Verdict::Invalid, "a later hello of stage 3 is invalid");
    const auto stage_of = [&](JsonValue stage) {
        return changed("hello-stage-3-in-v4-envelope.response.json",
            [&](JsonValue& root) { At(root, {"payload", "stage"}) = std::move(stage); });
    };
    Check(verdict_of(stage_of(Value(JsonKind::number, "5")), first) == Verdict::VersionMismatch, "stage 5 is a version mismatch");
    Check(verdict_of(stage_of(Value(JsonKind::number, "0")), first) == Verdict::VersionMismatch, "stage 0 is a version mismatch");
    Check(verdict_of(stage_of(Value(JsonKind::number, "3.0")), first) == Verdict::Invalid, "stage 3.0 is invalid");
    Check(verdict_of(stage_of(Value(JsonKind::number, "-3")), first) == Verdict::Invalid, "stage -3 is invalid");
    Check(verdict_of(stage_of(Value(JsonKind::number, "03")), first) == Verdict::Invalid, "stage 03 is invalid");
    Check(verdict_of(stage_of(Value(JsonKind::string, "3")), first) == Verdict::Invalid, "stage \"3\" is invalid");
    const std::string no_other_member = changed("hello-stage-3-in-v4-envelope.response.json",
        [](JsonValue& root) { At(root, {"payload"}).object.erase("pressRefusals"); });
    Check(verdict_of(no_other_member, first) == Verdict::VersionMismatch, "the other members of a hello of another stage are not read");
    // A hello of stage 4 that is wrong is invalid, not another version.
    const std::string broken_hello = changed("hello.response.json",
        [](JsonValue& root) { At(root, {"payload"}).object.erase("pressRefusals"); });
    Check(verdict_of(broken_hello, first) == Verdict::Invalid, "a broken hello of stage 4 is invalid");
    Check(verdict_of(ReadFile(fixtures / "hello.response.json"), first) == Verdict::Valid, "the hello of stage 4 is valid");
    // The other operations never read a mismatch.
    Check(verdict_of(other_stage, Expectation::ForState("wd-0001", aliases)) == Verdict::Invalid,
        "an answer of another stage to another operation is invalid");

    // The refusal of the protocol identity of v3.
    const std::string v3_refusal = ReadFile(fixtures / CaseOf(index, "v3-envelope-refusal-read-as-version-mismatch").object.at("response").string);
    Check(verdict_of(v3_refusal, first) == Verdict::VersionMismatch, "the v3 refusal is a version mismatch");
    Check(verdict_of(v3_refusal, later) == Verdict::Invalid, "the v3 refusal to a later hello is invalid");
    Check(verdict_of(v3_refusal, Expectation::ForRefusal("wd-0001")) == Verdict::Invalid, "the v3 refusal is invalid when a refusal of the v4 envelope is expected");
    Check(verdict_of(v3_refusal, Expectation::ForState("wd-0001", aliases)) == Verdict::Invalid, "the v3 refusal to a state is invalid");
    const auto v3_changed = [&](auto change) {
        JsonValue root = Parse(v3_refusal);
        change(root);
        return Write(root);
    };
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"payload", "detail"}) = Value(JsonKind::string, "another sentence"); }),
        first) == Verdict::Invalid, "the v3 refusal has the sentence of v3 and no other");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"requestId"}) = Value(JsonKind::string, "wd-0002"); }),
        first) == Verdict::Invalid, "the v3 refusal has the id of the request");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"requestId"}) = Value(JsonKind::string, "rejected"); }),
        first) == Verdict::Invalid, "the v3 refusal is not read with the id rejected");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"payload"}).object["code"] = Value(JsonKind::string, "calibrating"); }),
        first) == Verdict::Invalid, "the v3 refusal has no other member");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"resultCode"}) = Value(JsonKind::string, "UnknownPress"); }),
        first) == Verdict::Invalid, "the v3 refusal has the code of the protocol identity");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"success"}) = Value(JsonKind::boolean, {}, true); }),
        first) == Verdict::Invalid, "the v3 refusal is a refusal");
    Check(verdict_of(v3_changed([](JsonValue& root) { At(root, {"simulation"}) = Value(JsonKind::boolean, {}, true); }),
        first) == Verdict::Invalid, "the v3 refusal is not a simulation");
    // The refusal of v2 is not a neighbour.
    const std::string v2_refusal = ReadFile(fixtures / CaseOf(index, "v2-envelope-refusal-read-as-invalid").object.at("response").string);
    Check(verdict_of(v2_refusal, first) == Verdict::Invalid, "the v2 refusal is invalid");
}

template <typename Change>
void CheckMutation(const fs::path& fixtures, const char* file, const Expectation& expect, const char* name, Change change) {
    const std::string text = ReadFile(fixtures / file);
    const auto known = ParseWpdAgentV4Response(text, expect);
    Check(known.ok, name, known.violation);
    JsonValue root = Parse(text);
    change(root);
    const auto changed = ParseWpdAgentV4Response(Write(root), expect);
    Check(!changed.ok && changed.verdict == Verdict::Invalid, name, "mutated answer must be invalid");
}

// The same, for a change that the rules of the client do not refuse.
template <typename Change>
void CheckStillValid(const fs::path& fixtures, const char* file, const Expectation& expect, const char* name, Change change) {
    JsonValue root = Parse(ReadFile(fixtures / file));
    change(root);
    const auto changed = ParseWpdAgentV4Response(Write(root), expect);
    Check(changed.ok, name, changed.violation);
}

JsonValue& Calibration(JsonValue& root) { return At(root, {"payload", "calibration"}); }

// A row of the press table: allowed, with the reason that goes with it (none when it is allowed).
void SetPress(JsonValue& root, std::size_t index, bool allowed) {
    auto& row = At(root, {"payload", "presses", std::to_string(index)}).object;
    row.at("allowed") = Value(JsonKind::boolean, {}, allowed);
    row.at("reason") = Value(JsonKind::string, allowed ? std::string() : std::string("Not now"));
}

void SetCount(JsonValue& list, std::size_t count) {
    const JsonValue first = list.array.at(0);
    list.array.assign(count, first);
}

// Each check of the client is broken in one place of a state that is read, and the state is then invalid. The checks 3,
// 4 and 15 to 26 have a sample of their own as well (CheckCases); these are the other places and the checks of v3.
void CheckClientValidation(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto state = Expectation::ForState("wd-0002", aliases);
    const auto hello_request = ParseWpdAgentV4Request(ReadFile(fixtures / "hello.request.json"), aliases);
    const auto hello = Expect(hello_request.request, aliases);
    const auto capture_request = ParseWpdAgentV4Request(ReadFile(fixtures / "refuse-capture-live-not-running.request.json"), aliases);
    const auto capture = Expect(capture_request.request, aliases);
    const auto mutate = [&](const char* sample, const Expectation& expect, const char* name,
                            std::initializer_list<std::string_view> path, JsonValue replacement) {
        CheckMutation(fixtures, sample, expect, name, [&](JsonValue& root) { At(root, path) = std::move(replacement); });
    };
    const auto s = [&](const char* sample, const char* name, std::initializer_list<std::string_view> path, JsonValue replacement) {
        mutate(sample, state, name, path, std::move(replacement));
    };

    // Checks 1 and 25: the code of a refusal belongs to the press that was sent.
    mutate("refuse-capture-live-not-running.response.json", capture, "1 PressNotAllowed code belongs to the press",
        {"payload", "code"}, Value(JsonKind::string, "holdChanged"));
    mutate("refuse-capture-live-not-running.response.json", capture, "25 a code of v4 that is not a code of CapturePair",
        {"payload", "code"}, Value(JsonKind::string, "busy"));
    mutate("refuse-capture-live-not-running.response.json", capture, "25 a code that is not a code",
        {"payload", "code"}, Value(JsonKind::string, "rollback"));
    CheckMutation(fixtures, "refuse-capture-live-not-running.response.json", capture, "1 PressNotAllowed needs a code",
        [](JsonValue& root) { At(root, {"payload"}).object.erase("code"); });
    CheckMutation(fixtures, "refuse-capture-live-not-running.response.json", capture, "1 only PressNotAllowed has a code",
        [](JsonValue& root) {
            At(root, {"resultCode"}) = Value(JsonKind::string, "InvalidPressId");
            At(root, {"payload", "detail"}) = Value(JsonKind::string, std::string(WpdAgentV4RejectionDetail(Rejection::InvalidPressId)));
        });
    // Checks 2 and 15: the tables of hello.
    CheckMutation(fixtures, "hello.response.json", hello, "15 press refusal order", [](JsonValue& root) {
        auto& table = At(root, {"payload", "pressRefusals"}).array;
        std::swap(table.at(0), table.at(1));
    });
    CheckMutation(fixtures, "hello.response.json", hello, "15 press refusal count", [](JsonValue& root) {
        At(root, {"payload", "pressRefusals"}).array.pop_back();
    });
    CheckMutation(fixtures, "hello.response.json", hello, "15 the press table order", [](JsonValue& root) {
        auto& table = At(root, {"payload", "presses"}).array;
        std::swap(table.at(10), table.at(11));
    });
    mutate("hello.response.json", hello, "15 a refusal sentence of the calibration has no alias",
        {"payload", "pressRefusals", "25", "text"}, Value(JsonKind::string, "Check CAM-A"));
    mutate("hello.response.json", hello, "14 run id cannot appear before a result exists",
        {"payload", "pressRefusals", "0", "text"}, Value(JsonKind::string, "Result run-71-9"));

    // Checks 3 and 4 and the order of the code of capture.allowed.
    s("state-hold-power-cycle.response.json", "3 equivalent capture/press reasons",
        {"payload", "capture", "allowed", "reason"}, Value(JsonKind::string, "another reason"));
    s("state-hold-power-cycle.response.json", "4 hold prevents capture",
        {"payload", "capture", "allowed", "code"}, Value(JsonKind::string, "liveNotRunning"));
    s("state-cal-guide.response.json", "4 the open calibration says calibrating before anything else",
        {"payload", "capture", "allowed", "code"}, Value(JsonKind::string, "liveNotRunning"));
    s("state-cal-guide-hold.response.json", "4 the open calibration says calibrating even when a hold is up",
        {"payload", "capture", "allowed", "code"}, Value(JsonKind::string, "cameraHold"));
    s("state-capture-capturing.response.json", "4 a running capture says captureRunning",
        {"payload", "capture", "allowed", "code"}, Value(JsonKind::string, "calibrating"));
    s("state-cal-guide-hold.response.json", "4 holds cannot be listed when they cannot be read in an open calibration",
        {"payload", "holdsReadable"}, Value(JsonKind::boolean, {}, false));
    CheckStillValid(fixtures, "state-cal-guide.response.json", state, "4 holds that cannot be read are an empty list in an open calibration",
        [](JsonValue& root) { At(root, {"payload", "holdsReadable"}) = Value(JsonKind::boolean, {}, false); });

    // The checks of v3 that v4 keeps.
    CheckMutation(fixtures, "state-hold-unknown-record.response.json", state, "5 unique hold serials", [](JsonValue& root) {
        At(root, {"payload", "holds", "1", "holdSerial"}) = At(root, {"payload", "holds", "0", "holdSerial"});
    });
    CheckMutation(fixtures, "state-capture-composite-warning.response.json", state, "6 warning codes are unique",
        [](JsonValue& root) {
            auto& warnings = At(root, {"payload", "capture", "result", "warnings"}).array;
            warnings.at(1) = warnings.at(0);
        });
    s("state-capture-composite-warning.response.json", "7 original camera aliases are unique",
        {"payload", "capture", "result", "images", "2", "cameraAlias"}, Value(JsonKind::string, "CAM-A"));
    s("state-capture-composite-warning.response.json", "8 overLine follows the seam gate",
        {"payload", "capture", "result", "record", "overLine"}, Value(JsonKind::boolean, {}, false));
    s("state-capture-composite-warning-note.response.json", "8 a seam displacement warning needs a displacement over the tolerance",
        {"payload", "capture", "result", "warnings"}, [] {
            JsonValue warnings = Value(JsonKind::array);
            JsonValue warning = Value(JsonKind::object);
            warning.object["code"] = Value(JsonKind::string, "seam-displacement");
            warning.object["text"] = Value(JsonKind::string, "The seam may be displaced");
            warnings.array.push_back(std::move(warning));
            return warnings;
        }());
    s("state-capture-deadline.response.json", "8 deadline evidence matches camera side",
        {"payload", "capture", "result", "record", "pastDeadline"}, Value(JsonKind::boolean, {}, false));
    s("state-capture-composite.response.json", "9 ended has a result", {"payload", "capture", "result"}, JsonValue{});
    s("state-live-manual.response.json", "10 return to automatic requires a manual position",
        {"payload", "placement", "source"}, Value(JsonKind::string, "fixed-condition"));
    CheckMutation(fixtures, "state-cal-guide-manual.response.json", state, "10 return to automatic is refused while the calibration is open",
        [](JsonValue& root) { SetPress(root, 4, true); });
    s("state-live.response.json", "11 unread settings have no serial",
        {"payload", "settings", "settingsSerial"}, Value(JsonKind::number, "1"));
    s("state-live-manual.response.json", "12 absent photo tilt cannot be old",
        {"payload", "level", "0", "photoTilt", "old"}, Value(JsonKind::boolean, {}, true));
    s("state-live.response.json", "12 present photo tilt must explain the mark",
        {"payload", "level", "0", "photoTilt", "text"}, Value(JsonKind::array));
    s("state-live-tilt-arrows-1.response.json", "12 an arrow is a figure of a tilt and not of a parallel one",
        {"payload", "level", "0", "photoTilt", "state"}, Value(JsonKind::string, "parallel"));
    s("state-live-tilt-parallel-refused.response.json", "12 a refused tilt has no arrow",
        {"payload", "level", "1", "photoTilt", "figure"}, Value(JsonKind::string, "arrowUp"));
    s("state-live-tilt-arrows-1.response.json", "12 a figure is one of the ten",
        {"payload", "level", "0", "photoTilt", "figure"}, Value(JsonKind::string, "arrowNorth"));
    CheckMutation(fixtures, "state-capture-capturing.response.json", state, "13 capture blocks a hand step",
        [](JsonValue& root) {
            auto& step = At(root, {"payload", "presses", "2"}).object;
            step.at("allowed") = Value(JsonKind::boolean, {}, true);
            step.at("reason") = Value(JsonKind::string);
        });
    CheckMutation(fixtures, "state-capture-capturing.response.json", state, "13 capture blocks the opening of the calibration",
        [](JsonValue& root) { SetPress(root, 7, true); });
    s("state-capture-composite.response.json", "14 run id shape",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-1"));
    s("state-capture-composite.response.json", "14 first run id part fits the record store",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-" + std::string(14, '1') + "-1"));
    s("state-capture-composite.response.json", "14 second run id part fits the record store",
        {"payload", "capture", "result", "runId"}, Value(JsonKind::string, "run-1-" + std::string(11, '1')));
    s("state-capture-composite.response.json", "14 digest shape",
        {"payload", "capture", "result", "images", "0", "sha256"}, Value(JsonKind::string, std::string(63, 'b')));
    s("state-capture-composite.response.json", "14 run id is structural only",
        {"payload", "capture", "result", "rows", "0", "text"}, Value(JsonKind::string, "Result run-71-9"));
    s("state-capture-composite.response.json", "14 digest is structural only",
        {"payload", "capture", "result", "rows", "0", "text"}, Value(JsonKind::string, std::string(64, 'b')));
    s("state-capture-composite-warning.response.json", "camera alias is not part of a warning",
        {"payload", "capture", "result", "warnings", "0", "text"}, Value(JsonKind::string, "Check CAM-A"));
    s("state-live.response.json", "camera alias is not part of the settings confirmation",
        {"payload", "settings", "confirm", "text"}, Value(JsonKind::string, "Check CAM-A"));

    // Check 6 and 26: the choices of a result.
    CheckMutation(fixtures, "state-capture-failed.response.json", state, "6 a result of a pair has the retake choice", [](JsonValue& root) {
        At(root, {"payload", "capture", "result", "choices"}).array.clear();
    });
    CheckMutation(fixtures, "state-cal-idle-mat-failed.response.json", state, "26 a failed calibration shot has no choice", [](JsonValue& root) {
        At(root, {"payload", "capture", "result", "choices"}).array.push_back(Value(JsonKind::string, "retake"));
    });
    CheckMutation(fixtures, "state-cal-idle-mat-failed.response.json", state, "26 a row of the result has a kind of letters", [](JsonValue& root) {
        At(root, {"payload", "capture", "result", "rows", "0", "kind"}) = Value(JsonKind::string, "result1");
    });

    // Check 16: the calibration block.
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "16 the block has no other member", [](JsonValue& root) {
        Calibration(root).object["extra"] = Value(JsonKind::string, "x");
    });
    s("state-cal-guide.response.json", "16 the step is one of the nine", {"payload", "calibration", "phase"}, Value(JsonKind::string, "Guide"));
    s("state-cal-guide.response.json", "16 the choices fit the step", {"payload", "calibration", "choices"}, Value(JsonKind::array));
    s("state-cal-guide.response.json", "16 a step that is not idle has rows", {"payload", "calibration", "rows"}, Value(JsonKind::array));
    s("state-cal-guide.response.json", "16 the entry rows are never empty", {"payload", "calibration", "entryRows"}, Value(JsonKind::array));
    s("state-cal-guide.response.json", "16 the busy mark fits the step", {"payload", "calibration", "busy"}, Value(JsonKind::boolean, {}, true));
    s("state-cal-guide.response.json", "16 a choice has a known action", {"payload", "calibration", "choices", "0", "action"}, Value(JsonKind::string, "rollback"));
    s("state-cal-guide.response.json", "16 the capture of the guide step is none or ended",
        {"payload", "capture", "status"}, Value(JsonKind::string, "capturing"));
    s("state-cal-awaiting-drawing.response.json", "16 the capture of the step is none",
        {"payload", "capture", "status"}, Value(JsonKind::string, "ended"));
    s("state-cal-computing.response.json", "16 the live is stopped while the job runs",
        {"payload", "cameras", "0", "state"}, Value(JsonKind::string, "live"));
    s("state-cal-result-usable.response.json", "16 the choices follow the verdict",
        {"payload", "calibration", "outcome", "verdict"}, Value(JsonKind::string, "unusable"));
    s("state-cal-capturing-mat.response.json", "16 the choices of a calibration shot are none",
        {"payload", "calibration", "choices"}, [] {
            JsonValue choices = Value(JsonKind::array);
            JsonValue choice = Value(JsonKind::object);
            choice.object["action"] = Value(JsonKind::string, "abort");
            choice.object["label"] = Value(JsonKind::string, "Stop");
            choice.object["enabled"] = Value(JsonKind::boolean, {}, true);
            choice.object["reason"] = Value(JsonKind::string);
            choice.object["safe"] = Value(JsonKind::boolean, {}, false);
            choices.array.push_back(std::move(choice));
            return choices;
        }());
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "16 at most 16 entry rows",
        [](JsonValue& root) { SetCount(Calibration(root).object.at("entryRows"), 17); });
    CheckStillValid(fixtures, "state-cal-guide.response.json", state, "16 16 entry rows",
        [](JsonValue& root) { SetCount(Calibration(root).object.at("entryRows"), 16); });
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "16 at most 16 rows",
        [](JsonValue& root) { SetCount(Calibration(root).object.at("rows"), 17); });
    CheckStillValid(fixtures, "state-cal-guide.response.json", state, "16 16 rows with the same kind",
        [](JsonValue& root) { SetCount(Calibration(root).object.at("rows"), 16); });

    // Check 17: the choices and the press table.
    s("state-cal-guide.response.json", "17 only quit is the safe choice", {"payload", "calibration", "choices", "1", "safe"}, Value(JsonKind::boolean, {}, true));
    s("state-cal-guide.response.json", "17 an enabled choice has no reason", {"payload", "calibration", "choices", "0", "reason"}, Value(JsonKind::string, "A reason"));
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "17 the shoot row follows the shoot choice",
        [](JsonValue& root) { SetPress(root, 8, false); });
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "17 the leave row follows the leave choice",
        [](JsonValue& root) { SetPress(root, 11, false); });
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "17 the decide row follows the deciding choices",
        [](JsonValue& root) { SetPress(root, 10, true); });
    CheckMutation(fixtures, "state-cal-computing.response.json", state, "17 the abort row follows the abort choice",
        [](JsonValue& root) { SetPress(root, 9, false); });
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "17 the open row follows the open choice",
        [](JsonValue& root) { SetPress(root, 7, true); });
    CheckMutation(fixtures, "state-cal-result-usable.response.json", state, "17 a choice that cannot be disabled is enabled or it is not disabled",
        [](JsonValue& root) {
            auto& use = At(root, {"payload", "calibration", "choices", "0"}).object;
            use.at("enabled") = Value(JsonKind::boolean, {}, false);
            use.at("reason") = Value(JsonKind::string, "A reason");
        });
    CheckStillValid(fixtures, "state-cal-result-usable.response.json", state, "17 the quit choice is not refused when it is not safe",
        [](JsonValue& root) { At(root, {"payload", "calibration", "choices", "2", "safe"}) = Value(JsonKind::boolean, {}, false); });

    // Check 18: the presses of v3 while the calibration is open.
    CheckMutation(fixtures, "state-cal-guide.response.json", state, "18 a hand step is refused while the calibration is open",
        [](JsonValue& root) { SetPress(root, 2, true); });
    CheckMutation(fixtures, "state-cal-computing.response.json", state, "18 StartLive is refused while the job runs",
        [](JsonValue& root) { SetPress(root, 0, true); });
    CheckStillValid(fixtures, "state-cal-awaiting-drawing-live-stopped.response.json", state,
        "18 StartLive is accepted when the live was stopped between the two shots", [](JsonValue&) {});

    // Check 19: the outcome.
    s("state-cal-result-usable.response.json", "19 the verdict and the unverified kind agree (a verdict that needs a kind)",
        {"payload", "calibration", "outcome", "verdict"}, Value(JsonKind::string, "usableUnverified"));
    s("state-cal-result-unchecked.response.json", "19 the verdict and the unverified kind agree (a kind without the verdict)",
        {"payload", "calibration", "outcome", "verdict"}, Value(JsonKind::string, "usable"));
    s("state-cal-result-unchecked.response.json", "19 usableUnverified has a kind",
        {"payload", "calibration", "outcome", "unverifiedKind"}, Value(JsonKind::string, "none"));
    s("state-cal-result-usable.response.json", "19 a usable outcome has its seam columns",
        {"payload", "calibration", "outcome", "seamColumns"}, JsonValue{});
    s("state-cal-result-usable.response.json", "19 an outcome id is 1 or more",
        {"payload", "calibration", "outcome", "outcomeId"}, Value(JsonKind::number, "0"));
    s("state-cal-result-usable.response.json", "19 the run id of the outcome has its form",
        {"payload", "calibration", "outcome", "runId"}, Value(JsonKind::string, "run-1"));
    s("state-cal-result-usable.response.json", "19 the digest of an outcome image has its form",
        {"payload", "calibration", "outcome", "images", "0", "sha256"}, Value(JsonKind::string, std::string(63, 'b')));
    s("state-cal-result-usable.response.json", "19 the size of an outcome image is 1 or more",
        {"payload", "calibration", "outcome", "images", "0", "bytes"}, Value(JsonKind::number, "0"));
    s("state-cal-result-usable.response.json", "19 an outcome image part is one of the two",
        {"payload", "calibration", "outcome", "images", "0", "part"}, Value(JsonKind::string, "thumbnail"));
    s("state-cal-committing.response.json", "19 the outcome is shown in the step committing and not in composing",
        {"payload", "calibration", "phase"}, Value(JsonKind::string, "composing"));
    CheckStillValid(fixtures, "state-cal-result-usable.response.json", state, "19 an uppercase digest is read",
        [](JsonValue& root) {
            At(root, {"payload", "calibration", "outcome", "images", "0", "sha256"}) = Value(JsonKind::string, std::string(64, 'A'));
        });
    CheckStillValid(fixtures, "state-cal-result-usable.response.json", state, "19 there is no previous column",
        [](JsonValue& root) {
            At(root, {"payload", "calibration", "outcome", "seamColumns", "previousPx"}) = JsonValue{};
        });

    // Check 20: the purpose of a capture.
    s("state-cal-guide.response.json", "20 the purpose is none exactly when the status is none",
        {"payload", "capture", "purpose"}, Value(JsonKind::string, "pair"));
    s("state-cal-capturing-mat.response.json", "20 the purpose is one of the five",
        {"payload", "capture", "purpose"}, Value(JsonKind::string, "calibration"));
    s("state-cal-composing-decided.response.json", "20 a composing capture has no mat shot",
        {"payload", "capture", "purpose"}, Value(JsonKind::string, "calibrationMat"));
    s("state-cal-capturing-drawing.response.json", "20 the step capturingDrawing has the purpose calibrationDrawing",
        {"payload", "capture", "purpose"}, Value(JsonKind::string, "calibrationMat"));
    s("state-capture-capturing.response.json", "20 a capture that takes the shots has none of the purpose decided",
        {"payload", "capture", "purpose"}, Value(JsonKind::string, "calibrationDecided"));
    CheckStillValid(fixtures, "state-cal-idle-drawing-deadline.response.json", state, "20 a calibration shot that ended with a composite is read",
        [](JsonValue&) {});
    CheckStillValid(fixtures, "state-cal-idle-mat-failed.response.json", state, "20 the purpose of a shot that ended and the kind are not compared further",
        [](JsonValue& root) { At(root, {"payload", "capture", "purpose"}) = Value(JsonKind::string, "calibrationDrawing"); });

    // Check 21: the condition in force.
    s("state-cal-idle-updated-unchecked.response.json", "21 an unchecked mark has no empty chip",
        {"payload", "calibration", "inForce", "chip"}, Value(JsonKind::string));
    s("state-cal-idle-updated-unchecked.response.json", "21 an unchecked mark has its row",
        {"payload", "calibration", "inForce", "rows"}, Value(JsonKind::array));
    s("state-cal-idle-updated.response.json", "21 a checked mark has no chip",
        {"payload", "calibration", "inForce", "chip"}, Value(JsonKind::string, "A chip"));
    s("state-cal-idle-updated.response.json", "21 the mark is one of the five",
        {"payload", "calibration", "inForce", "mark"}, Value(JsonKind::string, "weird"));
    s("state-cal-idle-updated.response.json", "21 the sequence fits the range",
        {"payload", "calibration", "inForce", "sequence"}, Value(JsonKind::number, "1000000"));
    s("state-cal-idle-updated.response.json", "21 the sequence is 1 or more",
        {"payload", "calibration", "inForce", "sequence"}, Value(JsonKind::number, "0"));
    s("state-cal-guide-no-condition.response.json", "21 there is no sequence without a condition",
        {"payload", "calibration", "inForce", "sequence"}, Value(JsonKind::number, "3"));
    CheckStillValid(fixtures, "state-cal-idle-updated.response.json", state, "21 a sequence that is there with the mark notCalibrated is read",
        [](JsonValue& root) { At(root, {"payload", "calibration", "inForce", "mark"}) = Value(JsonKind::string, "notCalibrated"); });
    CheckStillValid(fixtures, "state-cal-idle-updated.response.json", state, "21 the largest sequence",
        [](JsonValue& root) { At(root, {"payload", "calibration", "inForce", "sequence"}) = Value(JsonKind::number, "999999"); });

    // Check 22: the suggestion.
    s("state-cal-idle-suggest.response.json", "22 a suggestion has a row", {"payload", "calibration", "suggest", "rows"}, Value(JsonKind::array));
    CheckMutation(fixtures, "state-cal-idle-suggest.response.json", state, "22 a suggestion has only rows", [](JsonValue& root) {
        At(root, {"payload", "calibration", "suggest"}).object["extra"] = Value(JsonKind::string, "x");
    });

    // Check 23: the serials of the calibration.
    s("state-cal-guide.response.json", "23 the flow serial fits the range", {"payload", "calibration", "flowSerial"}, Value(JsonKind::number, "2147483648"));
    s("state-cal-guide.response.json", "23 the flow serial has no sign", {"payload", "calibration", "flowSerial"}, Value(JsonKind::number, "-1"));
    s("state-cal-guide.response.json", "23 the flow serial has no leading zero", {"payload", "calibration", "flowSerial"}, Value(JsonKind::number, "0481259"));
    s("state-cal-guide.response.json", "23 the flow serial is a whole number", {"payload", "calibration", "flowSerial"}, Value(JsonKind::number, "481259.0"));
    CheckStillValid(fixtures, "state-cal-guide.response.json", state, "23 the largest flow serial",
        [](JsonValue& root) { At(root, {"payload", "calibration", "flowSerial"}) = Value(JsonKind::number, "2147483647"); });

    // Check 24: the sentences of the calibration.
    s("state-cal-guide.response.json", "24 a sentence of a choice has no alias",
        {"payload", "calibration", "choices", "0", "label"}, Value(JsonKind::string, "Shoot CAM-A"));
    s("state-cal-guide.response.json", "24 a sentence of a choice has at most 512 bytes",
        {"payload", "calibration", "choices", "0", "label"}, [] {
            std::string text;
            for (int index = 0; index < 171; ++index) text += "\xE3\x81\x82";
            return Value(JsonKind::string, text);
        }());
    s("state-cal-guide-hold.response.json", "24 the reason of a choice has no alias",
        {"payload", "calibration", "choices", "0", "reason"}, Value(JsonKind::string, "Leave and release the hold of CAM-B"));
    s("state-cal-idle-updated-unchecked.response.json", "24 the chip has no alias",
        {"payload", "calibration", "inForce", "chip"}, Value(JsonKind::string, "Unchecked CAM-A"));
    s("state-cal-idle-updated-unchecked.response.json", "24 the row of the condition in force has no time",
        {"payload", "calibration", "inForce", "rows", "0", "text"}, Value(JsonKind::string, "Since 12:30"));
    s("state-cal-idle-suggest.response.json", "24 a suggestion has no path",
        {"payload", "calibration", "suggest", "rows", "0", "text"}, Value(JsonKind::string, "See C:\\tools"));
    s("state-cal-result-usable.response.json", "24 a row of the result has no run id",
        {"payload", "calibration", "rows", "0", "text"}, Value(JsonKind::string, "Made in run-222-2"));
    s("state-cal-result-usable.response.json", "24 a row of the result has no long hex digits",
        {"payload", "calibration", "rows", "1", "text"}, Value(JsonKind::string, std::string(32, 'a')));
    s("state-cal-guide.response.json", "24 a reason of the press table has no alias",
        {"payload", "presses", "2", "reason"}, Value(JsonKind::string, "Not CAM-A"));
    CheckStillValid(fixtures, "state-cal-guide-hold.response.json", state, "24 the sentences of a hold may name an alias", [](JsonValue&) {});

    // The 25 codes of the warnings of a result are all read, in the place of a warning that has no rule of its own.
    for (const auto name : kWpdAgentV3WarningCodeNames) {
        if (name == "seam-displacement" || name == "seam-dx-unmeasured" || name == "seam-unmeasurable" ||
            name == "gate-not-run") {
            continue;
        }
        CheckStillValid(fixtures, "state-capture-composite-warning.response.json", state, std::string(name).c_str(),
            [&](JsonValue& root) {
                At(root, {"payload", "capture", "result", "warnings", "2", "code"}) = Value(JsonKind::string, std::string(name));
            });
    }
    s("state-capture-composite-warning.response.json", "the 26th spelling of a warning code is not a code",
        {"payload", "capture", "result", "warnings", "2", "code"}, Value(JsonKind::string, "camera-roll"));

    // A good answer of v4 read by the reader of an operation that it is not.
    CheckMutation(fixtures, "state-live.response.json", state, "the success code is the code of the operation", [](JsonValue& root) {
        At(root, {"resultCode"}) = Value(JsonKind::string, "AgentHello");
    });
}

// The ledger and the judgement of a press, and the order of the refusals of a CapturePair.
void CheckJudgement(const std::vector<std::string>& aliases) {
    using Outcome = WpdAgentV4PressLedger::Outcome;
    const auto id = [](std::uint32_t number) {
        const std::string text = std::to_string(number);
        return std::string(32U - text.size() - 1U, '0') + "a" + text;
    };
    WpdAgentV4PressLedger ledger;
    Check(ledger.Remember(Press::RecalibrationLeave, id(1)) == Outcome::Fresh && ledger.ControlSize() == 1U &&
        ledger.StepSize() == 0U, "a press of the calibration is a control press");
    Check(ledger.Remember(Press::StartLive, id(1)) == Outcome::AlreadySeen && ledger.Remember(Press::StepPosition, id(1)) == Outcome::AlreadySeen,
        "an id is single-use across the presses");
    Check(ledger.Remember(Press::StepPosition, id(2)) == Outcome::Fresh && ledger.StepSize() == 1U, "a step has its own table");
    Check(ledger.Remember(Press::RecalibrationOpen, "not-an-id") == Outcome::Invalid, "a bad id is not remembered");
    for (std::uint32_t index = 0; index + 2U < kWpdAgentV3ControlLedgerCapacity; ++index) {
        Check(ledger.Remember(Press::RecalibrationAbort, id(100U + index)) == Outcome::Fresh, "fill the control table");
    }
    Check(ledger.ControlSize() == kWpdAgentV3ControlLedgerCapacity - 1U, "the control table is nearly full");
    Check(ledger.Remember(Press::RecalibrationShoot, id(5000)) == Outcome::Fresh, "the last place");
    Check(ledger.Remember(Press::RecalibrationShoot, id(5001)) == Outcome::TableFull, "a full control table refuses a press of the calibration");
    Check(ledger.Remember(Press::StopLive, id(5002)) == Outcome::FreshNotRemembered, "StopLive is still judged when the table is full");

    // The order of the checks.
    WpdAgentV4Request request;
    request.request_id = "wd-0950";
    request.operation = Operation::Press;
    request.press = Press::RecalibrationShoot;
    request.press_id = id(7);
    request.seen_flow_serial = 1;
    int asked = 0;
    WpdAgentV4PressLedger fresh;
    const auto refuse_with = [&asked](WpdAgentV4PressCode code) {
        return [&asked, code]() -> std::optional<WpdAgentV4PressCode> {
            ++asked;
            return code;
        };
    };
    const auto none = [&asked]() -> std::optional<WpdAgentV4PressCode> {
        ++asked;
        return std::nullopt;
    };
    const auto judged = WpdAgentV4JudgePress(request, fresh, aliases, refuse_with(WpdAgentV4PressCode::NoCondition));
    Check(judged.rejection == Rejection::PressNotAllowed && judged.code == WpdAgentV4PressCode::NoCondition && judged.IdRemembered() && asked == 1,
        "a refusal of the session is a PressNotAllowed with its code, and the id is remembered");
    Check(BuildWpdAgentV4PressAnswer(request, judged) ==
        BuildWpdAgentV4PressNotAllowed(request.request_id, Press::RecalibrationShoot, WpdAgentV4PressCode::NoCondition), "the answer of a refusal");
    const auto again = WpdAgentV4JudgePress(request, fresh, aliases, none);
    Check(again.rejection == Rejection::PressAlreadySeen && asked == 1, "the second use of an id is refused before the session is asked");
    request.press_id = id(8);
    const auto wrong_code = WpdAgentV4JudgePress(request, fresh, aliases, refuse_with(WpdAgentV4PressCode::Busy));
    Check(wrong_code.rejection == Rejection::AgentFailure && !wrong_code.code.has_value(), "a code that is not a code of the press is not sent");
    request.press_id = id(9);
    const auto allowed = WpdAgentV4JudgePress(request, fresh, aliases, none);
    Check(!allowed.rejection.has_value() && BuildWpdAgentV4PressAnswer(request, allowed) ==
        BuildWpdAgentV4PressResponse(request.request_id, WpdAgentV4PressPayloadOf(request)), "an accepted press is repeated");
    request.press_id = id(10);
    const auto thrown = WpdAgentV4JudgePress(request, fresh, aliases, []() -> std::optional<WpdAgentV4PressCode> { throw std::runtime_error("x"); });
    Check(thrown.rejection == Rejection::AgentFailure, "a session that throws gives AgentFailure");
    WpdAgentV4Request step;
    step.request_id = "wd-0951";
    step.operation = Operation::Press;
    step.press = Press::StepPosition;
    step.press_id = id(11);
    step.camera_alias = aliases.front();
    const int before = asked;
    Check(WpdAgentV4JudgePress(step, fresh, aliases, none).rejection == Rejection::CameraNotMovable && asked == before,
        "the reference camera is not moved before the session is asked");
    step.press_id = id(12);
    step.camera_alias = "CAM-Z";
    Check(WpdAgentV4JudgePress(step, fresh, aliases, none).rejection == Rejection::UnknownCameraAlias, "a step names a registered camera");
    WpdAgentV4Request hello;
    hello.request_id = "wd-0952";
    Check(WpdAgentV4JudgePress(hello, fresh, aliases, none).rejection == Rejection::AgentFailure, "only a press is judged");

    // The order of the refusals of a CapturePair is the order of the table of its codes.
    WpdAgentV4CapturePairFacts facts;
    facts.capture_running = true;
    facts.calibrating = true;
    facts.holds_unreadable = true;
    facts.hold_up = true;
    facts.live_running = false;
    facts.composite_ready = false;
    facts.settings_write_hold = true;
    facts.seen_serial_matches = false;
    std::vector<WpdAgentV4PressCode> order;
    while (const auto code = WpdAgentV4CapturePairRefusal(facts)) {
        order.push_back(*code);
        if (*code == WpdAgentV4PressCode::CaptureRunning) facts.capture_running = false;
        else if (*code == WpdAgentV4PressCode::Calibrating) facts.calibrating = false;
        else if (*code == WpdAgentV4PressCode::HoldRecordUnreadable) facts.holds_unreadable = false;
        else if (*code == WpdAgentV4PressCode::CameraHold) facts.hold_up = false;
        else if (*code == WpdAgentV4PressCode::LiveNotRunning) facts.live_running = true;
        else if (*code == WpdAgentV4PressCode::CompositeNotReady) facts.composite_ready = true;
        else if (*code == WpdAgentV4PressCode::SettingsWriteHold) facts.settings_write_hold = false;
        else facts.seen_serial_matches = true;
    }
    const auto table = WpdAgentV4PressCodesOf(Press::CapturePair);
    Check(order.size() == table.size() && std::equal(order.begin(), order.end(), table.begin(), table.end()),
        "the refusals of a CapturePair come in the order of the table of its codes");
    WpdAgentV4CapturePairFacts clear;
    clear.live_running = true;
    clear.composite_ready = true;
    clear.seen_serial_matches = true;
    Check(!WpdAgentV4CapturePairRefusal(clear).has_value(), "a CapturePair that nothing stops is allowed");
}

// What the request reader refuses, and in which order.
std::string PressRequest(const std::string& fields) {
    return std::string("{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v4\",\"simulation\":false,\"marker\":\"WpdDual\",") +
        "\"requestId\":\"wd-0900\",\"operation\":\"press\",\"payload\":{" + fields + "}}";
}

void CheckRequestReader(const std::vector<std::string>& aliases) {
    const std::string id = "\"pressId\":\"0123456789abcdef0123456789abcdef\"";
    const auto refused = [&](const std::string& fields, Rejection expected, const char* name) {
        const auto parsed = ParseWpdAgentV4Request(PressRequest(fields), aliases);
        Check(!parsed.ok && parsed.rejection == expected && parsed.request_id == "wd-0900", name);
    };
    const auto accepted = [&](const std::string& fields, const char* name) {
        const auto parsed = ParseWpdAgentV4Request(PressRequest(fields), aliases);
        Check(parsed.ok, name);
        if (parsed.ok) Check(BuildWpdAgentV4Request(parsed.request) == PressRequest(fields), name, "round trip");
        return parsed;
    };
    const auto open = accepted("\"press\":\"RecalibrationOpen\"," + id, "RecalibrationOpen");
    Check(open.ok && open.request.press == Press::RecalibrationOpen, "RecalibrationOpen is read");
    const auto shoot = accepted("\"press\":\"RecalibrationShoot\"," + id + ",\"shot\":\"drawing\",\"seenFlowSerial\":2147483647",
        "RecalibrationShoot");
    Check(shoot.ok && shoot.request.shot == WpdAgentV4Shot::Drawing && shoot.request.seen_flow_serial == 2147483647U,
        "RecalibrationShoot is read");
    accepted("\"press\":\"RecalibrationAbort\"," + id + ",\"seenFlowSerial\":1", "RecalibrationAbort");
    const auto decide = accepted("\"press\":\"RecalibrationDecide\"," + id +
        ",\"decision\":\"useUnchecked\",\"seenFlowSerial\":7,\"seenOutcomeId\":9", "RecalibrationDecide");
    Check(decide.ok && decide.request.decision == WpdAgentV4Decision::UseUnchecked && decide.request.seen_outcome_id == 9U,
        "RecalibrationDecide is read");
    accepted("\"press\":\"RecalibrationLeave\"," + id + ",\"seenFlowSerial\":1", "RecalibrationLeave");

    refused("\"press\":\"RecalibrationRollback\"," + id, Rejection::UnknownPress, "there is no press that goes back to the earlier calibration");
    refused("\"press\":\"RecalibrationOpen\"," + id + ",\"seenFlowSerial\":1", Rejection::UnexpectedField, "RecalibrationOpen has no flow serial");
    refused("\"press\":\"RecalibrationShoot\"," + id + ",\"shot\":\"mat\"", Rejection::UnexpectedField, "RecalibrationShoot needs the flow serial");
    refused("\"press\":\"RecalibrationDecide\"," + id + ",\"decision\":\"use\",\"seenFlowSerial\":1", Rejection::UnexpectedField,
        "RecalibrationDecide needs the outcome id");
    refused("\"press\":\"RecalibrationShoot\"," + id + ",\"shot\":\"Mat\",\"seenFlowSerial\":1", Rejection::InvalidFieldType, "a shot is exact");
    refused("\"press\":\"RecalibrationShoot\"," + id + ",\"shot\":1,\"seenFlowSerial\":1", Rejection::InvalidFieldType, "a shot is a string");
    refused("\"press\":\"RecalibrationShoot\"," + id + ",\"shot\":\"both\",\"seenFlowSerial\":1", Rejection::InvalidFieldType, "a shot is in the table");
    refused("\"press\":\"RecalibrationDecide\"," + id + ",\"decision\":\"rollback\",\"seenFlowSerial\":1,\"seenOutcomeId\":1",
        Rejection::InvalidFieldType, "a decision is in the table");
    for (const char* bad : {"0", "-1", "01", "1.0", "1e0", "2147483648", "\"1\"", "null", "true"}) {
        refused("\"press\":\"RecalibrationLeave\"," + id + ",\"seenFlowSerial\":" + bad, Rejection::InvalidFieldType, "a bad flow serial");
        refused("\"press\":\"RecalibrationDecide\"," + id + ",\"decision\":\"use\",\"seenFlowSerial\":1,\"seenOutcomeId\":" + bad,
            Rejection::InvalidFieldType, "a bad outcome id");
    }
    // The order of the checks: the table of a value and the type come before the form of the press id.
    refused("\"press\":\"RecalibrationShoot\",\"pressId\":\"not-a-press-id\",\"shot\":\"both\",\"seenFlowSerial\":1",
        Rejection::InvalidFieldType, "a shot that is not in the table is refused before the press id");
    refused("\"press\":\"RecalibrationShoot\",\"pressId\":\"not-a-press-id\",\"shot\":\"mat\",\"seenFlowSerial\":1",
        Rejection::InvalidPressId, "the press id is checked when the rest is right");
    refused("\"press\":\"RecalibrationLeave\",\"pressId\":\"00000000000000000000000000000000\",\"seenFlowSerial\":1",
        Rejection::InvalidPressId, "a press id of zeros");
    refused("\"press\":\"RecalibrationLeave\",\"pressId\":\"0123456789ABCDEF0123456789abcdef\",\"seenFlowSerial\":1",
        Rejection::InvalidPressId, "a press id in upper case");

    // The writer refuses what the reader refuses.
    WpdAgentV4Request request;
    request.request_id = "wd-0901";
    request.operation = Operation::Press;
    request.press = Press::RecalibrationLeave;
    request.press_id = "0123456789abcdef0123456789abcdef";
    request.seen_flow_serial = 0;
    bool thrown = false;
    try {
        (void)BuildWpdAgentV4Request(request);
    } catch (const WpdAgentBuildError&) {
        thrown = true;
    }
    Check(thrown, "a request with the flow serial 0 is not written");
    thrown = false;
    try {
        (void)BuildWpdAgentV4PressNotAllowed("wd-0901", Press::RecalibrationLeave, WpdAgentV4PressCode::Busy);
    } catch (const WpdAgentBuildError&) {
        thrown = true;
    }
    Check(thrown, "a refusal with a code that is not a code of the press is not written");
}

// The writer of a state does not send what the reader refuses.
void CheckWriters(const fs::path& fixtures, const std::vector<std::string>& aliases) {
    const auto read = [&](const char* file) {
        const auto received = ParseWpdAgentV4Response(ReadFile(fixtures / file), Expectation::ForState("wd-0002", aliases));
        Check(received.ok, file, received.violation);
        return std::get<WpdAgentV4StatePayload>(received.response.payload);
    };
    const auto throws = [&](const WpdAgentV4StatePayload& state, const char* name) {
        bool thrown = false;
        try {
            (void)BuildWpdAgentV4StateResponse("wd-0002", state, aliases);
        } catch (const WpdAgentBuildError&) {
            thrown = true;
        }
        Check(thrown, name);
    };
    auto guide = read("state-cal-guide.response.json");
    Check(BuildWpdAgentV4StateResponse("wd-0002", guide, aliases) == Compact(ReadFile(fixtures / "state-cal-guide.response.json")),
        "a state is written as it is read");
    auto flow = guide;
    flow.calibration.flow_serial = 0;
    throws(flow, "a state with the flow serial 0 is not written");
    auto code = guide;
    code.capture.allowed.code = WpdAgentV4PressCode::LiveNotRunning;
    throws(code, "a state whose capture code is not calibrating while the calibration is open is not written");
    auto alias = guide;
    alias.calibration.entry_rows.front().text = "Check CAM-A";
    throws(alias, "a state with an alias in a calibration sentence is not written");
    auto missing = guide;
    missing.presses.pop_back();
    throws(missing, "a state with eleven presses is not written");
    auto outcome = read("state-cal-result-usable.response.json");
    outcome.calibration.outcome->seam_columns.reset();
    throws(outcome, "a usable outcome without the seam columns is not written");

    // The hello of v4: the table of refusals has every code once, in order.
    const auto hello = ParseWpdAgentV4Response(ReadFile(fixtures / "hello.response.json"), Expectation::ForFirstHello("wd-0001"));
    Check(hello.ok, "hello", hello.violation);
    auto table = std::get<WpdAgentV4HelloPayload>(hello.response.payload);
    Check(BuildWpdAgentV4HelloResponse("wd-0001", table) == Compact(ReadFile(fixtures / "hello.response.json")),
        "a hello is written as it is read");
    table.press_refusals.pop_back();
    bool thrown = false;
    try {
        (void)BuildWpdAgentV4HelloResponse("wd-0001", table);
    } catch (const WpdAgentBuildError&) {
        thrown = true;
    }
    Check(thrown, "a hello with 25 refusal sentences is not written");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: protocol_v4_tests <v4 fixtures> <v3 fixtures>\n";
        return 2;
    }
    try {
        const fs::path fixtures(argv[1]);
        const auto index = Parse(ReadFile(fixtures / "index.json"));
        const auto aliases = Strings(index.object.at("registeredAliases"));
        CheckTables();
        CheckIndex(index, fixtures);
        CheckCases(index, fixtures, aliases);
        CheckVersions(index, fixtures, fs::path(argv[2]), aliases);
        CheckFirstHelloVerdicts(index, fixtures, aliases);
        CheckClientValidation(fixtures, aliases);
        CheckRequestReader(aliases);
        CheckJudgement(aliases);
        CheckWriters(fixtures, aliases);
    } catch (const std::exception& error) {
        Check(false, "unexpected exception", error.what());
    }
    std::cout << "checks=" << checks << " failures=" << failures << '\n';
    return failures == 0 ? 0 : 1;
}
