// Contracts of the placement messages of the agent protocol v3 (#463): the operation `rigLayout` and the presses SwapSides, TurnCamera
// and TurnBoth. Header only: the request reader and writer (wpd_camera_agent_protocol_v3.hpp) and the answer writer and reader
// (wpd_camera_agent_v3_rig_layout.hpp). The samples are in tests/fixtures/wpd-camera-agent-v3 and listed in rig-layout-index.json; the C#
// codec reads the same files (tests/m3/FoundationTests/WpdCameraAgentProtocolV3Tests.RigLayout.cs).

#include "a0/phase0/experimental/wpd_camera_agent_protocol_v3.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_rig_layout.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace a0::phase0::experimental;
using a0::common::protocol_json::JsonKind;
using a0::common::protocol_json::JsonValue;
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
    [[noreturn]] static void Fail(std::string code, std::string message) { throw std::runtime_error(code + ": " + message); }
};

JsonValue Parse(std::string_view text) {
    return a0::common::protocol_json::BasicJsonParser<TestJsonPolicy, 1024U * 1024U>(text).Parse();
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

const JsonValue& Field(const JsonValue& object, std::string_view key) {
    const auto found = object.object.find(std::string(key));
    if (found == object.object.end()) throw std::runtime_error("manifest member is missing: " + std::string(key));
    return found->second;
}

bool HasField(const JsonValue& object, std::string_view key) { return object.object.find(std::string(key)) != object.object.end(); }

// The rule that the existing samples keep for their texts: no path, no identifier, no time, no date, no run id, no long digest.
bool TextIsClean(const JsonValue& value, std::string_view key = {}) {
    if (value.kind == JsonKind::object) {
        return std::ranges::all_of(value.object, [](const auto& field) { return TextIsClean(field.second, field.first); });
    }
    if (value.kind == JsonKind::array) {
        return std::ranges::all_of(value.array, [&](const auto& item) { return TextIsClean(item, key); });
    }
    if (value.kind != JsonKind::string) return true;
    constexpr std::array<std::string_view, 4> text_keys{"line", "recordNote", "reason", "detail"};
    if (std::ranges::find(text_keys, key) == text_keys.end()) return true;
    static const std::regex forbidden(
        R"([[:alpha:]]:[\\/]|\\|/users/|desktop-|usb#vid_|serial|[[:xdigit:]]{32,}|[0-9]{4}[-/][0-9]{1,2}[-/][0-9]{1,2}|[0-9]:[0-9]{2}|run-[0-9]+-[0-9]+)",
        std::regex::icase);
    return !std::regex_search(value.string, forbidden);
}

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};

// ---------------------------------------------------------------------------------------------------------------------------------
// The names

void TestNames() {
    Check(kWpdAgentV3OperationNames.size() == 19U && kWpdAgentV3OperationNames.back() == "rigLayout", "rigLayout is the last of the 19 operations");
    Check(WpdAgentV3OperationName(WpdAgentV3Operation::RigLayout) == "rigLayout", "the name of the operation");
    Check(WpdAgentV3OperationFromName("rigLayout") == std::optional<WpdAgentV3Operation>(WpdAgentV3Operation::RigLayout), "and its way back");
    Check(WpdAgentV3PressName(WpdAgentV3Press::SwapSides) == "SwapSides" && WpdAgentV3PressName(WpdAgentV3Press::TurnCamera) == "TurnCamera" &&
              WpdAgentV3PressName(WpdAgentV3Press::TurnBoth) == "TurnBoth",
        "the names of the three presses");
    Check(WpdAgentV3PressFromName("SwapSides") == std::optional<WpdAgentV3Press>(WpdAgentV3Press::SwapSides) &&
              WpdAgentV3PressFromName("TurnCamera") == std::optional<WpdAgentV3Press>(WpdAgentV3Press::TurnCamera) &&
              WpdAgentV3PressFromName("TurnBoth") == std::optional<WpdAgentV3Press>(WpdAgentV3Press::TurnBoth),
        "and their way back");
    Check(!WpdAgentV3PressFromName("swapSides").has_value() && !WpdAgentV3PressFromName("Swap").has_value(), "other spellings are not presses");
    Check(WpdAgentV3TurnDirectionName(WpdAgentV3TurnDirection::Clockwise) == "clockwise" &&
              WpdAgentV3TurnDirectionName(WpdAgentV3TurnDirection::Counterclockwise) == "counterclockwise",
        "the two turn directions");
    Check(WpdAgentV3TurnDirectionFromName("clockwise").has_value() && WpdAgentV3TurnDirectionFromName("counterclockwise").has_value() &&
              !WpdAgentV3TurnDirectionFromName("up").has_value() && !WpdAgentV3TurnDirectionFromName("left").has_value() &&
              !WpdAgentV3TurnDirectionFromName("Clockwise").has_value() && !WpdAgentV3TurnDirectionFromName("").has_value(),
        "and nothing else is a turn direction");
    Check(kWpdAgentV3ResultRigLayout == "RigLayout", "the success code of the operation");
    Check(WpdAgentV3SuccessCode(WpdAgentV3Operation::RigLayout) == "RigLayout", "and the one the table gives");
    Check(WpdAgentV3SuccessCode(WpdAgentV3Operation::Press) == "PressAccepted", "a placement press is answered like a press");
}

// The table that `hello` carries does not change: the presses of the placement are optional like the other optional operations.
void TestHelloTablesAreUnchanged() {
    Check(kWpdAgentV3PressNames.size() == 11U, "the press table of hello keeps its 11 presses");
    Check(kWpdAgentV3PressNames.back() == "AutoAdjust", "and its last press");
    Check(kWpdAgentV3PressCodeNames.size() == 17U, "the press code table of hello keeps its 17 codes");
    Check(kWpdAgentV3PressCodeNames.back() == "autoAdjustUnavailable", "and its last code");
    for (const std::string_view name : kWpdAgentV3PressNames) {
        Check(name != "SwapSides" && name != "TurnCamera" && name != "TurnBoth", "no press of the placement is in the table of hello");
    }
    for (const std::string_view name : kWpdAgentV3PressCodeNames) {
        Check(name.find("ayout") == std::string_view::npos && name.find("lacement") == std::string_view::npos, "no code is named for the placement");
    }
}

void TestPressCodes() {
    for (const WpdAgentV3Press press : {WpdAgentV3Press::SwapSides, WpdAgentV3Press::TurnCamera, WpdAgentV3Press::TurnBoth}) {
        Check(IsWpdAgentV3PressCodeOf(press, WpdAgentV3PressCode::CaptureRunning), "a placement press may be refused while a capture runs");
        Check(IsWpdAgentV3PressCodeOf(press, WpdAgentV3PressCode::SeenSerialChanged), "and when the serial on the screen is not the serial now");
        Check(IsWpdAgentV3PressCodeOf(press, WpdAgentV3PressCode::SettingsWriteHold), "and while the camera settings are written");
        Check(!IsWpdAgentV3PressCodeOf(press, WpdAgentV3PressCode::LiveNotRunning), "but not for Live that is not running");
        Check(!IsWpdAgentV3PressCodeOf(press, WpdAgentV3PressCode::CameraHold), "and not for a camera hold");
        Check(WpdAgentV3PressCodesOf(press).size() == 3U, "and for nothing else");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The samples

struct Case {
    std::string id;
    std::string kind;
    std::string operation;
    std::string result_code;
    std::string request_file;
    std::string response_file;
    std::string press;
    std::string press_code;
    std::string why;
    bool turn_offered{false};
    bool rig_layout_offered{true};
};

std::vector<Case> ReadCases(const JsonValue& manifest) {
    std::vector<Case> cases;
    for (const JsonValue& item : Field(manifest, "cases").array) {
        Case one;
        one.id = Field(item, "id").string;
        one.kind = Field(item, "kind").string;
        one.operation = Field(item, "operation").string;
        one.result_code = Field(item, "resultCode").string;
        one.request_file = Field(item, "request").string;
        one.response_file = Field(item, "response").string;
        if (HasField(item, "press")) one.press = Field(item, "press").string;
        if (HasField(item, "pressCode")) one.press_code = Field(item, "pressCode").string;
        if (HasField(item, "why")) one.why = Field(item, "why").string;
        if (HasField(item, "turnOffered")) one.turn_offered = Field(item, "turnOffered").boolean;
        if (HasField(item, "rigLayoutOffered")) one.rig_layout_offered = Field(item, "rigLayoutOffered").boolean;
        cases.push_back(std::move(one));
    }
    return cases;
}

void TestManifest(const fs::path& fixtures, const JsonValue& manifest, const std::vector<Case>& cases) {
    Check(Field(manifest, "fixtureSet").string == "wpd-camera-agent-v3-rig-layout" && Field(manifest, "marker").string == kWpdAgentMarker &&
              Field(manifest, "schemaVersion").string == kWpdAgentV3SchemaVersion,
        "the manifest names the set and the schema");
    std::vector<std::string> aliases;
    for (const JsonValue& alias : Field(manifest, "registeredAliases").array) aliases.push_back(alias.string);
    Check(aliases == kAliases, "the manifest's cameras are the two registered ones");
    Check(Field(manifest, "operations").array.size() == 1U && Field(manifest, "operations").array[0].string == "rigLayout", "the manifest lists the operation");
    std::vector<std::string> presses;
    for (const JsonValue& press : Field(manifest, "presses").array) presses.push_back(press.string);
    Check(presses == std::vector<std::string>({"SwapSides", "TurnCamera", "TurnBoth"}), "and the three presses");
    std::vector<std::string> directions;
    for (const JsonValue& direction : Field(manifest, "turnDirections").array) directions.push_back(direction.string);
    Check(directions == std::vector<std::string>({"clockwise", "counterclockwise"}), "and the two directions, in the order of the code");

    // Every code that a press may be refused with has a sample of its own for SwapSides, and the manifest agrees with the code.
    const JsonValue& codes = Field(manifest, "pressCodes");
    for (const std::string& name : presses) {
        const auto press = WpdAgentV3PressFromName(name);
        Check(press.has_value() && HasField(codes, name), "a press of the manifest is a press of the code", name);
        if (!press.has_value() || !HasField(codes, name)) continue;
        std::vector<std::string> listed;
        for (const JsonValue& code : Field(codes, name).array) listed.push_back(code.string);
        std::vector<std::string> own;
        for (const WpdAgentV3PressCode code : WpdAgentV3PressCodesOf(*press)) own.emplace_back(WpdAgentV3PressCodeName(code));
        Check(listed == own, "the codes of the manifest are the codes of the code, in order", name);
    }
    std::set<std::string> swap_codes;
    for (const Case& one : cases) {
        if (one.press == "SwapSides" && !one.press_code.empty()) swap_codes.insert(one.press_code);
    }
    Check(swap_codes == std::set<std::string>({"captureRunning", "seenSerialChanged", "settingsWriteHold"}), "each code of SwapSides has a sample");

    // The files of the set, by name, are exactly the files of the cases (and the manifest).
    std::set<std::string> listed;
    listed.insert("rig-layout-index.json");
    for (const Case& one : cases) {
        listed.insert(one.request_file);
        listed.insert(one.response_file);
        Check(one.request_file == one.id + ".request.json" && one.response_file == one.id + ".response.json", "a case's files are named by its id", one.id);
    }
    std::set<std::string> in_folder;
    for (const auto& file : fs::directory_iterator(fixtures)) {
        const std::string name = file.path().filename().string();
        if (name.rfind("rig-layout", 0) == 0 || name.rfind("swap-sides", 0) == 0 || name.rfind("turn-", 0) == 0) in_folder.insert(name);
    }
    Check(listed == in_folder, "the samples of the placement are exactly the samples of the manifest");
    std::set<std::string> ids;
    for (const Case& one : cases) ids.insert(one.id);
    Check(ids.size() == cases.size(), "an id is used once");
    const std::set<std::string> kinds{"accept", "refuse", "invalid"};
    for (const Case& one : cases) Check(kinds.count(one.kind) == 1U, "a known kind", one.id);

    // The kinds that the cases cover.
    const auto has = [&](std::string_view result_code, std::string_view kind) {
        return std::ranges::any_of(cases, [&](const Case& one) { return one.result_code == result_code && one.kind == kind; });
    };
    Check(has("RigLayout", "accept") && has("RigLayout", "invalid") && has("UnsupportedOperation", "refuse") && has("PressAccepted", "accept") &&
              has("UnknownPress", "refuse") && has("PressNotAllowed", "refuse") && has("UnexpectedField", "refuse") &&
              has("InvalidFieldType", "refuse") && has("UnknownDirection", "refuse") && has("UnknownCameraAlias", "refuse"),
        "the samples cover accepts, refusals of each kind and invalid answers");
}

WpdAgentV3OptionalParts PartsOf(const Case& one) {
    WpdAgentV3OptionalParts parts;
    parts.rig_layout = one.rig_layout_offered;
    parts.rig_layout_turn = one.turn_offered;
    return parts;
}

void TestCase(const fs::path& fixtures, const Case& one) {
    const std::string id = one.id;
    const std::string request = ReadFile(fixtures / one.request_file);
    const std::string answer = ReadFile(fixtures / one.response_file);
    Check(request.find('\r') == std::string::npos && answer.find('\r') == std::string::npos, "the samples have LF line ends", id);
    Check(!request.empty() && request.back() == '\n' && !answer.empty() && answer.back() == '\n', "and a closing line end", id);
    const JsonValue request_json = Parse(request);
    const JsonValue answer_json = Parse(answer);
    Check(TextIsClean(request_json) && TextIsClean(answer_json), "the texts of the samples are clean", id);
    Check(Field(answer_json, "success").boolean ||
              (HasField(Field(answer_json, "payload"), "detail") && Field(Field(answer_json, "payload"), "detail").kind == JsonKind::string),
        "a refusal has a detail", id);
    const std::string compact_answer = Compact(answer);
    const std::string compact_request = Compact(request);
    Check(Field(answer_json, "resultCode").string == one.result_code, "the code of the sample is the code of the manifest", id);
    Check(Field(request_json, "requestId").string == Field(answer_json, "requestId").string, "the answer names the request", id);

    const auto parsed = ParseWpdAgentV3Request(request, kAliases, false, false, false, PartsOf(one));
    const std::string request_id = Field(request_json, "requestId").string;

    if (one.operation == "rigLayout") {
        if (one.kind == "refuse") {
            Check(!parsed.ok, "the request is refused", id);
            if (parsed.ok) return;
            Check(std::string(WpdAgentV3RejectionCode(parsed.rejection)) == one.result_code, "with the code of the sample", id);
            Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, "and the refusal's bytes", id);
            const auto read = ParseWpdAgentV3RigLayoutResponse(answer, request_id, kAliases);
            Check(read.ok && read.refusal.has_value() && *read.refusal == parsed.rejection, "the client's reader takes the refusal", id);
            return;
        }
        Check(parsed.ok && parsed.request.operation == WpdAgentV3Operation::RigLayout, "the request is read", id);
        if (parsed.ok) {
            Check(BuildWpdAgentV3Request(parsed.request) == compact_request, "and written back to the same bytes", id);
        }
        const auto read = ParseWpdAgentV3RigLayoutResponse(answer, request_id, kAliases);
        if (one.kind == "invalid") {
            Check(!read.ok && !read.violation.empty(), "the reader refuses the answer", id + " (" + one.why + ")");
            return;
        }
        Check(read.ok && !read.refusal.has_value(), "the reader takes the answer", id + " " + read.violation);
        if (!read.ok) return;
        Check(CheckWpdAgentV3RigLayout(read.layout, kAliases) == nullptr, "and it keeps the rules", id);
        Check(BuildWpdAgentV3RigLayoutResponse(request_id, read.layout, kAliases) == compact_answer, "the answer is written back to the same bytes", id);
        // The same answer is refused when the client's hello lists other cameras, or no camera.
        const std::vector<std::string> others{"CAM-A", "CAM-C"};
        Check(!ParseWpdAgentV3RigLayoutResponse(answer, request_id, others).ok, "a body that hello does not list is refused", id);
        // An answer to another request is refused.
        Check(!ParseWpdAgentV3RigLayoutResponse(answer, "wd-1", kAliases).ok, "an answer with another request id is refused", id);
        return;
    }

    // A press.
    const auto press = WpdAgentV3PressFromName(one.press);
    Check(press.has_value(), "the press of the manifest is a press", id);
    if (!press.has_value()) return;
    WpdAgentV3PressPayload sent;
    sent.press = *press;
    if (parsed.ok) {
        Check(parsed.request.operation == WpdAgentV3Operation::Press && parsed.request.press == *press, "the request is the press", id);
        Check(BuildWpdAgentV3Request(parsed.request) == compact_request, "and is written back to the same bytes", id);
        sent = WpdAgentV3PressPayloadOf(parsed.request);
    }
    if (one.kind == "accept") {
        Check(parsed.ok, "the press is read", id);
        if (!parsed.ok) return;
        Check(BuildWpdAgentV3PressResponse(parsed.request.request_id, sent) == compact_answer, "the acceptance repeats the press", id);
        const auto read = ParseWpdAgentV3RigLayoutPressResponse(answer, request_id, sent);
        Check(read.ok && !read.refusal.has_value() && read.press.has_value(), "the client's reader takes the acceptance", id + " " + read.violation);
        if (read.ok && read.press.has_value()) {
            Check(read.press->press == sent.press && read.press->press_id == sent.press_id &&
                      read.press->seen_rig_layout_serial == sent.seen_rig_layout_serial && read.press->camera_alias == sent.camera_alias &&
                      (sent.press == WpdAgentV3Press::SwapSides || read.press->turn_direction == sent.turn_direction),
                "and finds the press that was sent", id);
        }
        return;
    }
    Check(one.kind == "refuse", "a press has no invalid answer", id);
    if (one.result_code == "PressNotAllowed") {
        // A refusal of the session: the request itself is whole, and the code of the refusal is named by the sample.
        Check(parsed.ok, "the press is read, and the session refuses it", id);
        const auto code = WpdAgentV3PressCodeFromName(one.press_code);
        Check(code.has_value() && IsWpdAgentV3PressCodeOf(*press, *code), "the code of the manifest is a code of the press", id);
    } else {
        Check(!parsed.ok, "the press is refused", id);
        if (parsed.ok) return;
        Check(std::string(WpdAgentV3RejectionCode(parsed.rejection)) == one.result_code, "with the code of the sample", id);
        Check(BuildWpdAgentV3Rejection(parsed.rejection, parsed.request_id) == compact_answer, "and the refusal's bytes", id);
    }
    const auto read = ParseWpdAgentV3RigLayoutPressResponse(answer, request_id, sent);
    Check(read.ok && read.refusal.has_value() && !read.press.has_value(), "the client's reader takes the refusal", id + " " + read.violation);
    if (read.ok && read.refusal.has_value()) {
        Check(std::string(WpdAgentV3RejectionCode(*read.refusal)) == one.result_code, "and its code", id);
    }
}

// The answer of two bodies turned the opposite ways ([10] of the twelve placements: B on the left by one quarter turn, A on the right by
// three): the reader finds every field, and the same values written give the bytes of the sample. The C# codec reads the same file to
// the same values (WpdCameraAgentProtocolV3Tests.RigLayout.cs).
void TestOppositeTurns(const fs::path& fixtures) {
    const std::string answer = ReadFile(fixtures / "rig-layout-opposite.response.json");
    const auto read = ParseWpdAgentV3RigLayoutResponse(answer, "wd-9106", kAliases);
    Check(read.ok && !read.refusal.has_value(), "the answer of the opposite turns is read", read.violation);
    if (!read.ok) return;
    WpdAgentV3RigLayout expected;
    expected.rig_layout_serial = 5;
    expected.left = {"CAM-B", 1, "左: CAM-B"};
    expected.right = {"CAM-A", 3, "右: CAM-A"};
    expected.calibrated = false;
    // Sentence 1, as the other samples of a placement that is not calibrated carry it (this test reads the codec only).
    expected.line = Field(Field(Parse(ReadFile(fixtures / "rig-layout-turned.response.json")), "payload"), "line").string;
    expected.record_note = "";
    expected.swap_sides = {true, ""};
    expected.turn = WpdAgentV3RigLayoutChange{true, ""};
    Check(read.layout == expected, "with B on the left by 1, A on the right by 3, not calibrated, sentence 1, both changes allowed");
    Check(BuildWpdAgentV3RigLayoutResponse("wd-9106", expected, kAliases) == Compact(answer), "and the values written are the sample's bytes");
    // The counts are each side's own: the same answer with the counts exchanged is another answer.
    auto exchanged = expected;
    std::swap(exchanged.left.quarter_turns, exchanged.right.quarter_turns);
    Check(BuildWpdAgentV3RigLayoutResponse("wd-9106", exchanged, kAliases) != Compact(answer), "the counts are bound to their sides");
}

// A refusal of the session (the press was read, the session does not allow it now) is written by the session's refusal builder.
void TestPressNotAllowed(const fs::path& fixtures, const std::vector<Case>& cases) {
    for (const Case& one : cases) {
        if (one.result_code != "PressNotAllowed") continue;
        const auto press = WpdAgentV3PressFromName(one.press);
        const auto code = WpdAgentV3PressCodeFromName(one.press_code);
        Check(press.has_value() && code.has_value(), "a PressNotAllowed sample names a press and a code", one.id);
        if (!press || !code) continue;
        const std::string answer = ReadFile(fixtures / one.response_file);
        const JsonValue json = Parse(answer);
        const auto parsed = ParseWpdAgentV3Request(ReadFile(fixtures / one.request_file), kAliases, false, false, false, PartsOf(one));
        Check(parsed.ok, "the press of a PressNotAllowed sample is read", one.id);
        Check(BuildWpdAgentV3PressNotAllowed(Field(json, "requestId").string, *press, *code) == Compact(answer), "and the refusal's bytes", one.id);
        Check(Field(Field(json, "payload"), "code").string == one.press_code, "with the code of the manifest", one.id);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The request reader

std::string PressRequest(std::string_view payload_members) {
    return std::string("{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"wd-9901\",") +
           "\"operation\":\"press\",\"payload\":{" + std::string(payload_members) + "}}";
}

constexpr std::string_view kPressId = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1a1";

void TestRequestReader() {
    WpdAgentV3OptionalParts all;
    all.rig_layout = true;
    all.rig_layout_turn = true;
    const std::string id(kPressId);
    const auto read = [&](const std::string& payload, WpdAgentV3OptionalParts parts) {
        return ParseWpdAgentV3Request(PressRequest(payload), kAliases, false, false, false, parts);
    };
    const std::string swap = "\"press\":\"SwapSides\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":";

    // The serial: 1 to 2,147,483,647.
    for (const std::string_view serial : {"1", "2", "2147483647"}) {
        const auto parsed = read(swap + std::string(serial), all);
        Check(parsed.ok && parsed.request.seen_rig_layout_serial == static_cast<std::uint32_t>(std::stoul(std::string(serial))),
            std::string("the serial ") + std::string(serial) + " is read");
    }
    for (const std::string_view serial : {"0", "-1", "2147483648", "1.0", "1e0", "\"1\"", "true", "null", "[]", "{}", "4294967297"}) {
        const auto parsed = read(swap + std::string(serial), all);
        Check(!parsed.ok && parsed.rejection == WpdAgentV3Rejection::InvalidFieldType, std::string("the serial ") + std::string(serial) + " is refused");
    }
    Check(!read(swap + "01", all).ok, "the serial 01 is refused");
    // The fields.
    Check(!read("\"press\":\"SwapSides\",\"pressId\":\"" + id + "\"", all).ok, "SwapSides without a serial is refused");
    Check(read("\"press\":\"SwapSides\",\"pressId\":\"" + id + "\"", all).rejection == WpdAgentV3Rejection::UnexpectedField, "as a field that is missing");
    Check(read(swap + "3,\"direction\":\"clockwise\"", all).rejection == WpdAgentV3Rejection::UnexpectedField, "SwapSides with a direction is refused");
    Check(read(swap + "3,\"cameraAlias\":\"CAM-A\"", all).rejection == WpdAgentV3Rejection::UnexpectedField, "SwapSides with a camera is refused");
    Check(read(swap + "3,\"seenSerial\":3", all).rejection == WpdAgentV3Rejection::UnexpectedField, "SwapSides with the serial of the picture is refused");
    // The offers: nothing is read for a press the Agent did not offer, and the answer is the answer to an unknown press. An Agent from
    // before stage 2 of #463 offers rigLayout without the turns; from stage 2 on both are offered.
    WpdAgentV3OptionalParts none;
    Check(read(swap + "3", none).rejection == WpdAgentV3Rejection::UnknownPress, "SwapSides without rigLayout is an unknown press");
    WpdAgentV3OptionalParts no_turn;
    no_turn.rig_layout = true;
    Check(read(swap + "3", no_turn).ok, "SwapSides with rigLayout is read");
    const std::string turn_camera = "\"press\":\"TurnCamera\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"cameraAlias\":\"CAM-B\",\"direction\":\"clockwise\"";
    const std::string turn_both = "\"press\":\"TurnBoth\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"direction\":\"counterclockwise\"";
    Check(read(turn_camera, no_turn).rejection == WpdAgentV3Rejection::UnknownPress, "TurnCamera without the turns is an unknown press");
    Check(read(turn_both, no_turn).rejection == WpdAgentV3Rejection::UnknownPress, "TurnBoth without the turns is an unknown press");
    WpdAgentV3OptionalParts turn_only;
    turn_only.rig_layout_turn = true;
    Check(read(turn_camera, turn_only).rejection == WpdAgentV3Rejection::UnknownPress, "TurnCamera needs rigLayout too");
    const auto camera = read(turn_camera, all);
    Check(camera.ok && camera.request.camera_alias == "CAM-B" && camera.request.turn_direction == WpdAgentV3TurnDirection::Clockwise &&
              camera.request.seen_rig_layout_serial == 3U,
        "TurnCamera is read with its camera, its direction and its serial");
    const auto both = read(turn_both, all);
    Check(both.ok && both.request.turn_direction == WpdAgentV3TurnDirection::Counterclockwise && both.request.camera_alias.empty(),
        "TurnBoth is read with its direction and no camera");
    // The camera and the direction.
    const auto with_alias = [&](std::string_view alias) {
        return read("\"press\":\"TurnCamera\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"cameraAlias\":\"" + std::string(alias) +
                        "\",\"direction\":\"clockwise\"",
            all);
    };
    Check(with_alias("CAM-A").ok && with_alias("CAM-B").ok, "either registered camera may be turned");
    Check(with_alias("CAM-C").rejection == WpdAgentV3Rejection::UnknownCameraAlias, "a camera that is not registered is refused");
    Check(!with_alias("cam-a").ok, "an alias in lower case is refused");
    for (const std::string_view direction : {"up", "down", "left", "right", "rotateCw", "Clockwise", "cw", ""}) {
        const auto parsed = read("\"press\":\"TurnBoth\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"direction\":\"" + std::string(direction) + "\"", all);
        Check(!parsed.ok && parsed.rejection == WpdAgentV3Rejection::UnknownDirection, std::string("the direction '") + std::string(direction) + "' is refused");
    }
    Check(read("\"press\":\"TurnBoth\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"direction\":1", all).rejection == WpdAgentV3Rejection::InvalidFieldType,
        "a direction that is not a string is refused");
    Check(read(turn_both + ",\"cameraAlias\":\"CAM-A\"", all).rejection == WpdAgentV3Rejection::UnexpectedField, "TurnBoth with a camera is refused");
    Check(read("\"press\":\"TurnCamera\",\"pressId\":\"" + id + "\",\"rigLayoutSerial\":3,\"direction\":\"clockwise\"", all).rejection ==
              WpdAgentV3Rejection::UnexpectedField,
        "TurnCamera without a camera is refused");
    // A press id that is used twice, and a press id of the wrong shape, are for the layers that already judge them: the shape is judged here.
    Check(read("\"press\":\"SwapSides\",\"pressId\":\"xyz\",\"rigLayoutSerial\":3", all).rejection == WpdAgentV3Rejection::InvalidPressId,
        "a press id of the wrong shape is refused");

    // The operation.
    const std::string operation = "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"wd-9902\","
                                  "\"operation\":\"rigLayout\",\"payload\":{}}";
    Check(ParseWpdAgentV3Request(operation, kAliases, false, false, false, all).ok, "rigLayout is read when it is offered");
    Check(ParseWpdAgentV3Request(operation, kAliases, false, false, false, none).rejection == WpdAgentV3Rejection::UnsupportedOperation,
        "and is an unsupported operation when it is not");
    Check(ParseWpdAgentV3Request(operation, kAliases, false, false, false, turn_only).rejection == WpdAgentV3Rejection::UnsupportedOperation,
        "the turns alone do not offer it");
    std::string with_field = operation;
    with_field.replace(with_field.find("{}"), 2, "{\"serial\":1}");
    Check(ParseWpdAgentV3Request(with_field, kAliases, false, false, false, all).rejection == WpdAgentV3Rejection::UnexpectedField,
        "rigLayout takes no field");

    // Stopping: the Agent offers neither (the dispatcher sets both off); with them off every one of the four is refused as not known.
    Check(ParseWpdAgentV3Request(operation, kAliases, false, false, false, WpdAgentV3OptionalParts{}).rejection == WpdAgentV3Rejection::UnsupportedOperation,
        "nothing is offered by default");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The answer: the writer and the reader

WpdAgentV3RigLayout Layout() {
    WpdAgentV3RigLayout layout;
    layout.rig_layout_serial = 5;
    layout.left = {"CAM-B", 0, "\xE5\xB7\xA6: CAM-B"};
    layout.right = {"CAM-A", 0, "\xE5\x8F\xB3: CAM-A"};
    layout.calibrated = true;
    layout.swap_sides = {true, ""};
    return layout;
}

bool BuildThrows(const WpdAgentV3RigLayout& layout) {
    try {
        (void)BuildWpdAgentV3RigLayoutResponse("wd-9903", layout, kAliases);
    } catch (...) {
        return true;
    }
    return false;
}

void TestWriter() {
    const WpdAgentV3RigLayout layout = Layout();
    Check(CheckWpdAgentV3RigLayout(layout, kAliases) == nullptr, "the base answer keeps the rules");
    const std::string text = BuildWpdAgentV3RigLayoutResponse("wd-9903", layout, kAliases);
    Check(text.find("\"payload\":{\"rigLayoutSerial\":5,\"left\":{\"camera\":\"CAM-B\",\"quarterTurns\":0,\"heading\":\"") != std::string::npos,
        "the members stand in the documented order");
    Check(text.find("\"calibrated\":true,\"line\":\"\",\"recordNote\":\"\",\"swapSides\":{\"allowed\":true,\"reason\":\"\"},\"turn\":null}}") != std::string::npos,
        "the end of the payload");
    const auto read = ParseWpdAgentV3RigLayoutResponse(text, "wd-9903", kAliases);
    Check(read.ok && read.layout == layout, "a written answer reads back as it was");

    // Each rule that the writer holds.
    const auto broken = [](const std::function<void(WpdAgentV3RigLayout&)>& change) {
        WpdAgentV3RigLayout layout = Layout();
        change(layout);
        return layout;
    };
    Check(BuildThrows(broken([](auto& l) { l.rig_layout_serial = 0; })), "serial 0 is not written");
    Check(BuildThrows(broken([](auto& l) { l.rig_layout_serial = kWpdAgentV3MaxCounter + 1U; })), "a serial over the counter is not written");
    Check(!BuildThrows(broken([](auto& l) { l.rig_layout_serial = kWpdAgentV3MaxCounter; })), "the largest serial is written");
    Check(BuildThrows(broken([](auto& l) { l.right.camera = "CAM-B"; l.right.heading = "\xE5\x8F\xB3: CAM-B"; })), "one camera on both sides is not written");
    Check(BuildThrows(broken([](auto& l) { l.left.camera = "CAM-Z"; l.left.heading = "\xE5\xB7\xA6: CAM-Z"; })), "a camera that hello does not list is not written");
    Check(BuildThrows(broken([](auto& l) { l.left.quarter_turns = 4; })), "four quarter turns are not written");
    Check(!BuildThrows(broken([](auto& l) { l.left.quarter_turns = 3; l.right.quarter_turns = 3; })), "three quarter turns are written");
    Check(BuildThrows(broken([](auto& l) { l.left.heading = "\xE5\x8F\xB3: CAM-B"; })), "a heading of the other side is not written");
    Check(BuildThrows(broken([](auto& l) { l.left.heading = "CAM-B"; })), "a heading without its words is not written");
    Check(BuildThrows(broken([](auto& l) { l.calibrated = false; })), "not calibrated without a line is not written");
    Check(BuildThrows(broken([](auto& l) { l.line = "line"; })), "calibrated with a line is not written");
    Check(BuildThrows(broken([](auto& l) { l.calibrated = false; l.line = "CAM-A is not calibrated"; })), "a line that names a camera is not written");
    Check(!BuildThrows(broken([](auto& l) { l.calibrated = false; l.line = "not calibrated"; })), "a line of plain words is written");
    Check(BuildThrows(broken([](auto& l) { l.record_note = "see C:\\settings"; })), "a note that names a path is not written");
    Check(BuildThrows(broken([](auto& l) { l.swap_sides = {false, ""}; })), "a refused change without a reason is not written");
    Check(BuildThrows(broken([](auto& l) { l.swap_sides = {true, "reason"}; })), "an allowed change with a reason is not written");
    Check(BuildThrows(broken([](auto& l) { l.swap_sides = {false, "CAM-A is busy"}; })), "a reason that names a camera is not written");
    Check(BuildThrows(broken([](auto& l) { l.turn = WpdAgentV3RigLayoutChange{false, ""}; })), "a refused turn without a reason is not written");
    Check(!BuildThrows(broken([](auto& l) { l.turn = WpdAgentV3RigLayoutChange{true, ""}; })), "an allowed turn is written");
    Check(BuildThrows(broken([](auto& l) { l.record_note = std::string(600, 'x'); })), "a note over the text limit is not written");
    try {
        (void)BuildWpdAgentV3RigLayoutResponse("bad id", layout, kAliases);
        Check(false, "a request id of the wrong shape is not written");
    } catch (...) {
        Check(true, "a request id of the wrong shape is not written");
    }
}

std::string Replace(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    if (at == std::string::npos) throw std::runtime_error("mutation target not found: " + std::string(from));
    text.replace(at, from.size(), to);
    return text;
}

void TestReaderMutations() {
    const std::string good = BuildWpdAgentV3RigLayoutResponse("wd-9903", Layout(), kAliases);
    const auto read = [&](const std::string& text) { return ParseWpdAgentV3RigLayoutResponse(text, "wd-9903", kAliases); };
    Check(read(good).ok, "the base answer is read");
    const auto refused = [&](const std::string& text, std::string_view name) { Check(!read(text).ok, name); };
    refused(Replace(good, "\"rigLayoutSerial\":5", "\"rigLayoutSerial\":0"), "serial 0");
    refused(Replace(good, "\"rigLayoutSerial\":5", "\"rigLayoutSerial\":2147483648"), "a serial over the counter");
    refused(Replace(good, "\"rigLayoutSerial\":5", "\"rigLayoutSerial\":5.0"), "a serial with a point");
    refused(Replace(good, "\"rigLayoutSerial\":5", "\"rigLayoutSerial\":\"5\""), "a serial as a string");
    refused(Replace(good, "\"rigLayoutSerial\":5,", ""), "no serial");
    refused(Replace(good, "\"quarterTurns\":0,\"heading\":\"\xE5\xB7\xA6", "\"quarterTurns\":4,\"heading\":\"\xE5\xB7\xA6"), "four quarter turns");
    refused(Replace(good, "\"quarterTurns\":0,\"heading\":\"\xE5\xB7\xA6", "\"quarterTurns\":-1,\"heading\":\"\xE5\xB7\xA6"), "minus one quarter turn");
    refused(Replace(good, "\"quarterTurns\":0,\"heading\":\"\xE5\xB7\xA6", "\"quarterTurns\":1.5,\"heading\":\"\xE5\xB7\xA6"), "one and a half turns");
    refused(Replace(good, "\"quarterTurns\":0,\"heading\":\"\xE5\xB7\xA6", "\"quarterTurns\":\"0\",\"heading\":\"\xE5\xB7\xA6"), "turns as a string");
    refused(Replace(good, "\"calibrated\":true", "\"calibrated\":\"true\""), "calibrated as a string");
    refused(Replace(good, "\"calibrated\":true", "\"calibrated\":false"), "calibrated false with an empty line");
    refused(Replace(good, "\"line\":\"\"", "\"line\":\"x\""), "a line while calibrated");
    refused(Replace(good, "\"recordNote\":\"\"", "\"recordNote\":null"), "a note that is null");
    refused(Replace(good, "\"recordNote\":\"\",", ""), "no note");
    refused(Replace(good, "\"allowed\":true,\"reason\":\"\"}", "\"allowed\":true,\"reason\":\"x\"}"), "a reason while allowed");
    refused(Replace(good, "\"allowed\":true,\"reason\":\"\"}", "\"allowed\":false,\"reason\":\"\"}"), "not allowed without a reason");
    refused(Replace(good, "\"allowed\":true,\"reason\":\"\"}", "\"allowed\":1,\"reason\":\"\"}"), "allowed as a number");
    refused(Replace(good, "\"turn\":null", "\"turn\":false"), "a turn that is false");
    refused(Replace(good, "\"turn\":null", "\"turn\":{}"), "a turn without members");
    refused(Replace(good, "\"turn\":null", "\"turn\":{\"allowed\":true}"), "a turn without a reason");
    refused(Replace(good, "\"turn\":null", "\"turn\":{\"allowed\":true,\"reason\":\"\",\"extra\":1}"), "a turn with another member");
    refused(Replace(good, "\"calibrated\":true", "\"extra\":1,\"calibrated\":true"), "a member that is not documented");
    refused(Replace(good, "\"camera\":\"CAM-B\"", "\"camera\":\"CAM-B\",\"extra\":1"), "a side with another member");
    refused(Replace(good, "\"camera\":\"CAM-B\"", "\"camera\":\"CAM-A\""), "one camera on both sides");
    refused(Replace(good, "\"camera\":\"CAM-B\"", "\"camera\":\"CAM-C\""), "a camera that is not listed");
    refused(Replace(good, "\"success\":true", "\"success\":false"), "a success that says it failed");
    refused(Replace(good, "\"resultCode\":\"RigLayout\"", "\"resultCode\":\"Hello\""), "another success code");
    refused(Replace(good, "\"simulation\":false", "\"simulation\":true"), "a simulation");
    refused(Replace(good, "\"marker\":\"WpdDual\"", "\"marker\":\"Other\""), "another marker");
    refused(Replace(good, "\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\"", "\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\""), "another schema");
    refused(good + "x", "data after the value");
    refused(good.substr(0, good.size() - 1), "a cut answer");
    refused("", "an empty answer");
    refused("[]", "an array");

    // A refusal: a known code, its fixed sentence, nothing more.
    const std::string refusal =
        "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"wd-9903\",\"success\":false,"
        "\"resultCode\":\"UnsupportedOperation\",\"payload\":{\"detail\":\"the operation is not supported\"}}";
    const auto taken = read(refusal);
    Check(taken.ok && taken.refusal == std::optional<WpdAgentV3Rejection>(WpdAgentV3Rejection::UnsupportedOperation), "a refusal is read");
    refused(Replace(refusal, "the operation is not supported", "this Agent has no layout"), "a refusal with another sentence");
    refused(Replace(refusal, "UnsupportedOperation", "SomethingElse"), "a refusal with an unknown code");
    refused(Replace(refusal, "UnsupportedOperation", "UnknownPress"), "a refusal of a press for the operation");
    refused(Replace(refusal, "\"payload\":{\"detail\"", "\"payload\":{\"extra\":1,\"detail\"") , "a refusal with another member");
    refused(Replace(refusal, "UnsupportedOperation", "UnknownCameraAlias"), "a refusal about a camera for the operation");
    // A refusal for another request id is only taken for the rejected id.
    const std::string rejected = Replace(refusal, "wd-9903", "rejected");
    Check(read(rejected).ok, "a refusal with the id 'rejected' is taken");
    refused(Replace(refusal, "wd-9903", "wd-9904"), "a refusal for another request");
}

void TestPressReaderMutations() {
    WpdAgentV3PressPayload sent;
    sent.press = WpdAgentV3Press::TurnCamera;
    sent.press_id = std::string(kPressId);
    sent.seen_rig_layout_serial = 3;
    sent.camera_alias = "CAM-B";
    sent.turn_direction = WpdAgentV3TurnDirection::Clockwise;
    const std::string good = BuildWpdAgentV3PressResponse("wd-9905", sent);
    const auto read = [&](const std::string& text, const WpdAgentV3PressPayload& payload) {
        return ParseWpdAgentV3RigLayoutPressResponse(text, "wd-9905", payload);
    };
    Check(read(good, sent).ok, "the base acceptance is read");
    const auto refused = [&](const std::string& text, std::string_view name) { Check(!read(text, sent).ok, name); };
    refused(Replace(good, "\"rigLayoutSerial\":3", "\"rigLayoutSerial\":4"), "an acceptance with another serial");
    refused(Replace(good, "CAM-B", "CAM-A"), "an acceptance for another camera");
    refused(Replace(good, "\"clockwise\"", "\"counterclockwise\""), "an acceptance for another direction");
    refused(Replace(good, "TurnCamera", "TurnBoth"), "an acceptance of another press");
    refused(Replace(good, std::string(kPressId), std::string(32, 'b')), "an acceptance of another press id");
    refused(Replace(good, "\"direction\":\"clockwise\"", "\"direction\":\"clockwise\",\"extra\":1"), "an acceptance with another member");
    refused(Replace(good, "\"cameraAlias\":\"CAM-B\",", ""), "an acceptance without the camera");
    refused(Replace(good, "PressAccepted", "Hello"), "an acceptance with another code");
    WpdAgentV3PressPayload not_a_press = sent;
    not_a_press.press = WpdAgentV3Press::StartLive;
    Check(!read(good, not_a_press).ok, "a press that is not a press of the placement is not read here");

    // The refusal codes of a press: the common ones, the press ones, a camera for TurnCamera, a direction for a turn.
    const auto refusal = [](std::string_view code, std::string_view detail, std::string_view press_code = {}) {
        std::string text = "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v3\",\"simulation\":false,\"marker\":\"WpdDual\",\"requestId\":\"wd-9905\","
                           "\"success\":false,\"resultCode\":\"" + std::string(code) + "\",\"payload\":{\"detail\":\"" + std::string(detail) + "\"";
        if (!press_code.empty()) text += ",\"code\":\"" + std::string(press_code) + "\"";
        return text + "}}";
    };
    Check(read(refusal("UnknownPress", "the press is not in the press table"), sent).ok, "UnknownPress is a refusal of a placement press");
    Check(read(refusal("UnknownCameraAlias", "the camera alias is not a registered alias"), sent).ok, "UnknownCameraAlias is a refusal of TurnCamera");
    Check(read(refusal("UnknownDirection", "the direction is not in the direction table"), sent).ok, "UnknownDirection is a refusal of TurnCamera");
    Check(read(refusal("PressNotAllowed", "the press is not allowed in the current state", "captureRunning"), sent).ok, "PressNotAllowed with captureRunning");
    Check(!read(refusal("PressNotAllowed", "the press is not allowed in the current state", "liveNotRunning"), sent).ok,
        "PressNotAllowed with a code that the press does not have is refused");
    Check(!read(refusal("PressNotAllowed", "the press is not allowed in the current state"), sent).ok, "PressNotAllowed without a code is refused");
    Check(!read(refusal("PressNotAllowed", "the press is not allowed in the current state", "nonsense"), sent).ok, "PressNotAllowed with an unknown code is refused");
    Check(!read(refusal("UnknownPress", "other words"), sent).ok, "a refusal with another sentence is refused");
    WpdAgentV3PressPayload swap = sent;
    swap.press = WpdAgentV3Press::SwapSides;
    Check(!ParseWpdAgentV3RigLayoutPressResponse(refusal("UnknownCameraAlias", "the camera alias is not a registered alias"), "wd-9905", swap).ok,
        "SwapSides has no camera to refuse");
    Check(!ParseWpdAgentV3RigLayoutPressResponse(refusal("UnknownDirection", "the direction is not in the direction table"), "wd-9905", swap).ok,
        "SwapSides has no direction to refuse");
    WpdAgentV3PressPayload both = sent;
    both.press = WpdAgentV3Press::TurnBoth;
    Check(ParseWpdAgentV3RigLayoutPressResponse(refusal("UnknownDirection", "the direction is not in the direction table"), "wd-9905", both).ok,
        "TurnBoth refuses a direction");
    Check(!ParseWpdAgentV3RigLayoutPressResponse(refusal("UnknownCameraAlias", "the camera alias is not a registered alias"), "wd-9905", both).ok,
        "TurnBoth has no camera to refuse");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: a0_wpd_camera_agent_rig_layout_protocol_tests <fixtures folder of wpd-camera-agent-v3>\n";
        return 2;
    }
    try {
        const fs::path fixtures = argv[1];
        TestNames();
        TestHelloTablesAreUnchanged();
        TestPressCodes();
        TestRequestReader();
        TestWriter();
        TestReaderMutations();
        TestPressReaderMutations();
        const JsonValue manifest = Parse(ReadFile(fixtures / "rig-layout-index.json"));
        const std::vector<Case> cases = ReadCases(manifest);
        TestManifest(fixtures, manifest, cases);
        for (const Case& one : cases) TestCase(fixtures, one);
        TestPressNotAllowed(fixtures, cases);
        TestOppositeTurns(fixtures);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
