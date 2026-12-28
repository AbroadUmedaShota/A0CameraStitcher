#include "a0/phase0/experimental/wpd_camera_agent_protocol_v2.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_press_judge.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_response_reader.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v2_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Contract tests for the C++ side of `a0.camera-agent.wpd-dual.v2`.
//
// Four kinds of checks:
//   1. Every case of tests/fixtures/wpd-camera-agent-v2/index.json: the request
//      is judged the way the document says (the codec for the form of the
//      request, the press id ledger, the step target rule, and a small state
//      rule that stands in for the session). The request is written again by the
//      builder and the expected response file is read with the strict reader and
//      written again by the builders; both are compared with the sample byte for
//      byte (the sample with its white space outside strings taken out).
//   2. The v1 codec (the real one, not changed by this test) refuses the v2
//      requests and does not read the v2 responses, and the v2 codec refuses the
//      v1 samples.
//   3. Table-driven refusals, limits, text rules and mutations of the responses.
//   4. The press id ledger, including the full tables.
//
// The same samples are read by tests/m3/FoundationTests/WpdCameraAgentProtocolV2Tests.cs.
// Nothing here opens a camera, a pipe or a process.

namespace {

using namespace a0::phase0::experimental;
using ::a0::common::protocol_json::JsonKind;
using ::a0::common::protocol_json::JsonValue;

int failures = 0;

void Check(bool condition, std::string_view message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void CheckNamed(bool condition, std::string_view group, std::string_view name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << group << ": " << name << '\n';
    }
}

// ---------------------------------------------------------------------------
// JSON helpers (the test's own reader, independent of the codec's checks)
// ---------------------------------------------------------------------------

struct TestPolicy {
    [[noreturn]] static void Fail(std::string code, std::string message) {
        throw std::runtime_error(code + ": " + message);
    }
};

using TestParser =
    ::a0::common::protocol_json::BasicJsonParser<TestPolicy, 8U * 1024U * 1024U>;

JsonValue ParseJson(const std::string& text) { return TestParser(text).Parse(); }

std::string Serialize(const JsonValue& value) {
    return ::a0::common::protocol_json::SerializeJsonWith<TestPolicy>(value);
}

JsonValue Str(std::string value) {
    JsonValue result;
    result.kind = JsonKind::string;
    result.string = std::move(value);
    return result;
}

JsonValue Num(std::string lexeme) {
    JsonValue result;
    result.kind = JsonKind::number;
    result.string = std::move(lexeme);
    return result;
}

JsonValue Bool(bool value) {
    JsonValue result;
    result.kind = JsonKind::boolean;
    result.boolean = value;
    return result;
}

JsonValue Null() { return JsonValue{}; }

JsonValue Obj(std::vector<std::pair<std::string, JsonValue>> members) {
    JsonValue result;
    result.kind = JsonKind::object;
    for (auto& member : members) result.object[member.first] = std::move(member.second);
    return result;
}

JsonValue Arr(std::vector<JsonValue> items) {
    JsonValue result;
    result.kind = JsonKind::array;
    result.array = std::move(items);
    return result;
}

std::optional<std::string> ReadFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::nullopt;
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

// The text with the white space outside strings taken out. The builders write
// this form, and the samples are the same JSON with indentation.
std::string Compact(const std::string& text) {
    std::string output;
    bool in_string = false;
    bool escaped = false;
    for (const char c : text) {
        if (in_string) {
            output.push_back(c);
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        output.push_back(c);
        if (c == '"') in_string = true;
    }
    return output;
}

// A node of a document by a path of keys and array positions.
JsonValue* Find(JsonValue& root, std::initializer_list<std::string_view> path) {
    JsonValue* node = &root;
    for (const std::string_view step : path) {
        if (node->kind == JsonKind::array) {
            const std::size_t index = static_cast<std::size_t>(std::stoul(std::string(step)));
            if (index >= node->array.size()) return nullptr;
            node = &node->array[index];
        } else if (node->kind == JsonKind::object) {
            const auto found = node->object.find(std::string(step));
            if (found == node->object.end()) return nullptr;
            node = &found->second;
        } else {
            return nullptr;
        }
    }
    return node;
}

// ---------------------------------------------------------------------------
// Independent leak scan (does not call the codec's own check)
// ---------------------------------------------------------------------------

bool HasLeak(const std::string& raw_json) {
    if (raw_json.find('\\') != std::string::npos) return true;  // paths, UNC, escapes
    std::string lower = raw_json;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    for (const char* needle : {"usb#vid_", "serial", "desktop-", "/users/", "c:/", "\\\\?\\"}) {
        if (lower.find(needle) != std::string::npos) return true;
    }
    static const std::regex hex64("[0-9a-f]{64}");
    static const std::regex date("[0-9]{4}[-/][0-9]{2}[-/][0-9]{2}");
    static const std::regex time("[0-9]{1,2}:[0-9]{2}:[0-9]{2}");
    static const std::regex year("20[0-9]{2}");
    return std::regex_search(lower, hex64) || std::regex_search(lower, date) ||
           std::regex_search(lower, time) || std::regex_search(lower, year);
}

// The scan above on the text values of a response (the keys are the document's own words, such as
// "placementSerial", and the JPEG text can hold a long run of letters that are also hex digits).
void CollectStrings(const JsonValue& node, std::string& output) {
    switch (node.kind) {
    case JsonKind::string:
        output += node.string;
        output += '\n';
        break;
    case JsonKind::array:
        for (const auto& element : node.array) CollectStrings(element, output);
        break;
    case JsonKind::object:
        for (const auto& [key, value] : node.object) {
            if (key == "frameBase64") continue;
            CollectStrings(value, output);
        }
        break;
    default:
        break;
    }
}

bool ResponseHasLeak(const std::string& response) {
    std::string text;
    CollectStrings(ParseJson(response), text);
    // The line breaks that separate the values are not part of any value.
    for (char& c : text) {
        if (c == '\n') c = ' ';
    }
    return HasLeak(text);
}

// ---------------------------------------------------------------------------
// Fixture set
// ---------------------------------------------------------------------------

struct Synthesis {
    std::string from;
    std::size_t total_bytes{};
};

struct FixtureCase {
    std::string id;
    std::string operation;
    std::string kind;
    std::string precondition;
    std::optional<std::string> request_file;
    std::optional<Synthesis> synthesis;
    std::string response_file;
    std::string result_code;
    std::vector<std::string> after;
};

struct Fixtures {
    std::filesystem::path directory;
    std::vector<std::string> aliases;
    std::vector<std::string> movable_aliases;
    std::vector<std::string> directions;
    std::vector<std::string> sizes;
    std::string refusal_details_file;
    std::vector<FixtureCase> cases;
    std::vector<FixtureCase> v1_codec_cases;
};

std::string StringOf(const JsonValue& object, const char* key) {
    const auto found = object.object.find(key);
    if (found == object.object.end() || found->second.kind != JsonKind::string) return {};
    return found->second.string;
}

std::vector<std::string> StringsOf(const JsonValue& object, const char* key) {
    std::vector<std::string> result;
    for (const auto& element : object.object.at(key).array) result.push_back(element.string);
    return result;
}

FixtureCase CaseOf(const JsonValue& entry) {
    FixtureCase item;
    item.id = StringOf(entry, "id");
    item.operation = StringOf(entry, "operation");
    item.kind = StringOf(entry, "kind");
    item.precondition = StringOf(entry, "precondition");
    item.response_file = StringOf(entry, "response");
    item.result_code = StringOf(entry, "resultCode");
    if (entry.object.contains("request")) item.request_file = StringOf(entry, "request");
    if (entry.object.contains("requestSynthesis")) {
        const JsonValue& synthesis = entry.object.at("requestSynthesis");
        item.synthesis = Synthesis{
            StringOf(synthesis, "from"),
            static_cast<std::size_t>(
                std::stoull(synthesis.object.at("padWithTrailingSpacesToTotalBytes").string))};
    }
    if (entry.object.contains("after")) {
        for (const auto& after : entry.object.at("after").array) item.after.push_back(after.string);
    }
    return item;
}

std::optional<Fixtures> LoadFixtures(const std::filesystem::path& directory) {
    const auto text = ReadFile(directory / "index.json");
    if (!text.has_value()) return std::nullopt;
    const JsonValue root = ParseJson(*text);
    Fixtures fixtures;
    fixtures.directory = directory;

    Check(StringOf(root, "schemaVersion") == kWpdAgentV2SchemaVersion,
          "index schemaVersion is the v2 schema");
    Check(StringOf(root, "marker") == kWpdAgentMarker, "index marker is the marker");

    const JsonValue& limits = root.object.at("limits");
    const auto number_of = [&limits](const char* key) -> std::size_t {
        return static_cast<std::size_t>(std::stoull(limits.object.at(key).string));
    };
    Check(number_of("maxRequestBytes") == kWpdAgentMaxRequestBytes, "index request limit");
    Check(number_of("maxResponseBytes") == kWpdAgentMaxResponseBytes, "index response limit");
    Check(number_of("maxFrameBytes") == kWpdAgentMaxFrameBytes, "index frame byte limit");
    Check(number_of("maxFrameWidth") == kWpdAgentMaxFrameDimension, "index frame width limit");
    Check(number_of("maxFrameHeight") == kWpdAgentMaxFrameDimension, "index frame height limit");
    Check(number_of("maxCompositeFrameBytes") == kWpdAgentV2MaxCompositeFrameBytes,
          "index composite frame byte limit");
    Check(number_of("maxCompositeFrameWidth") == kWpdAgentV2MaxCompositeFrameDimension,
          "index composite frame width limit");
    Check(number_of("maxCompositeFrameHeight") == kWpdAgentV2MaxCompositeFrameDimension,
          "index composite frame height limit");
    Check(number_of("maxTextBytes") == kWpdAgentMaxTextBytes, "index text limit");
    Check(number_of("maxCompositeRows") == kWpdAgentV2MaxCompositeRows, "index row limit");
    Check(number_of("maxCameras") == kWpdAgentMaxCameras, "index camera limit");

    fixtures.aliases = StringsOf(root, "registeredAliases");
    fixtures.movable_aliases = StringsOf(root, "movableAliases");
    fixtures.directions = StringsOf(root, "directions");
    fixtures.refusal_details_file = StringOf(root, "refusalDetails");
    fixtures.sizes = StringsOf(root, "sizes");
    for (const auto& entry : root.object.at("cases").array) fixtures.cases.push_back(CaseOf(entry));
    for (const auto& entry : root.object.at("v1Codec").object.at("cases").array) {
        fixtures.v1_codec_cases.push_back(CaseOf(entry));
    }
    return fixtures;
}

std::string ReadFixture(const Fixtures& fixtures, const std::string& name) {
    const auto text = ReadFile(fixtures.directory / name);
    CheckNamed(text.has_value(), "fixture file exists", name);
    return text.value_or(std::string());
}

std::string RequestText(const Fixtures& fixtures, const FixtureCase& item) {
    if (item.request_file.has_value()) return ReadFixture(fixtures, *item.request_file);
    std::string text = ReadFixture(fixtures, item.synthesis->from);
    if (text.size() < item.synthesis->total_bytes) {
        text.append(item.synthesis->total_bytes - text.size(), ' ');
    }
    return text;
}

const FixtureCase* CaseById(const Fixtures& fixtures, std::string_view id) {
    for (const FixtureCase& item : fixtures.cases) {
        if (item.id == id) return &item;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// What the reader is told about the request it answers
// ---------------------------------------------------------------------------

// The reader has no default expectation: the operation and the request id are always given. These build the
// expectation that fits an answer text (its own request id, and the operation its success code names; a refusal
// is read as an answer to a hello).
WpdAgentV2Operation OperationOfResultCode(std::string_view result_code) {
    for (const WpdAgentV2Operation candidate :
         {WpdAgentV2Operation::Hello, WpdAgentV2Operation::State, WpdAgentV2Operation::Press,
          WpdAgentV2Operation::Frame, WpdAgentV2Operation::CompositeFrame}) {
        if (WpdAgentV2SuccessCode(candidate) == result_code) return candidate;
    }
    return WpdAgentV2Operation::Hello;
}

WpdAgentV2ResponseExpectation ExpectationOfRoot(const JsonValue& root, const std::vector<std::string>& aliases) {
    using Expectation = WpdAgentV2ResponseExpectation;
    const std::string id = StringOf(root, "requestId");
    if (!root.object.at("success").boolean) return Expectation::ForRefusal(id);
    const JsonValue& payload = root.object.at("payload");
    switch (OperationOfResultCode(StringOf(root, "resultCode"))) {
    case WpdAgentV2Operation::Hello: return Expectation::ForHello(id, aliases);
    case WpdAgentV2Operation::State: return Expectation::ForState(id, aliases);
    case WpdAgentV2Operation::Press: {
        WpdAgentV2PressPayload sent;
        (void)wpd_agent_v2_detail::ReadPressPayload(payload, sent);
        return Expectation::ForPress(id, sent);
    }
    case WpdAgentV2Operation::Frame: return Expectation::ForFrame(id, StringOf(payload, "cameraAlias"), aliases);
    case WpdAgentV2Operation::CompositeFrame: return Expectation::ForCompositeFrame(id);
    }
    return Expectation::ForRefusal(id);
}

WpdAgentV2ResponseExpectation ExpectationOfAnswer(const std::string& answer, const std::vector<std::string>& aliases) {
    return ExpectationOfRoot(ParseJson(answer), aliases);
}

// The expectation for an answer that the builders wrote with the request id "r-1" (or another) for a hello, a state
// or a composite frame. The other operations carry more (the press, the camera) and are built where they are read.
WpdAgentV2ResponseExpectation ExpectationOf(WpdAgentV2Operation operation, std::string request_id = "r-1") {
    using Expectation = WpdAgentV2ResponseExpectation;
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    switch (operation) {
    case WpdAgentV2Operation::Hello: return Expectation::ForHello(std::move(request_id), aliases);
    case WpdAgentV2Operation::State: return Expectation::ForState(std::move(request_id), aliases);
    case WpdAgentV2Operation::CompositeFrame: return Expectation::ForCompositeFrame(std::move(request_id));
    default: break;
    }
    throw std::logic_error("ExpectationOf is for a hello, a state or a composite frame");
}

// ---------------------------------------------------------------------------
// A reference for what the session decides (the codec does not decide these)
// ---------------------------------------------------------------------------

struct Outcome {
    bool success{};
    std::string code;
    std::string request_id;
};

bool IsLiveLike(std::string_view precondition) {
    return precondition == "live" || precondition == "liveStepped" ||
           precondition == "liveNotBuilt" || precondition == "liveChecking";
}

Outcome Judge(
    std::string_view precondition, WpdAgentV2PressLedger& ledger, const std::string& request,
    const std::vector<std::string>& aliases) {
    const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(request, aliases);
    if (!parsed.ok) {
        return Outcome{false, std::string(WpdAgentV2RejectionCode(parsed.rejection)),
                       parsed.request_id};
    }
    const WpdAgentV2Request& item = parsed.request;
    const auto refuse = [&item](WpdAgentV2Rejection rejection) {
        return Outcome{false, std::string(WpdAgentV2RejectionCode(rejection)), item.request_id};
    };
    const auto accept = [&item]() {
        return Outcome{true, std::string(WpdAgentV2SuccessCode(item.operation)), item.request_id};
    };
    switch (item.operation) {
    case WpdAgentV2Operation::Hello:
    case WpdAgentV2Operation::State:
        return accept();
    case WpdAgentV2Operation::Press: {
        const auto allowed_now = [&]() {
            switch (item.press) {
            case WpdAgentV2Press::StartLive:
                return precondition == "initial" || precondition == "idle";
            case WpdAgentV2Press::StopLive:
                return IsLiveLike(precondition) || precondition == "failed";
            case WpdAgentV2Press::StepPosition:
                return IsLiveLike(precondition);
            }
            return false;
        };
        const WpdAgentV2PressJudgment judgment = WpdAgentV2JudgePress(item, ledger, aliases, allowed_now);
        return judgment.rejection.has_value() ? refuse(*judgment.rejection) : accept();
    }
    case WpdAgentV2Operation::Frame: {
        const bool available = IsLiveLike(precondition) ||
            (precondition == "failed" && item.camera_alias == "CAM-B");
        return available ? accept() : refuse(WpdAgentV2Rejection::LiveViewFrameUnavailable);
    }
    case WpdAgentV2Operation::CompositeFrame:
        return IsLiveLike(precondition) ? accept()
                                        : refuse(WpdAgentV2Rejection::CompositeFrameUnavailable);
    }
    return refuse(WpdAgentV2Rejection::AgentFailure);
}

// Writes the response that was read, with the builders.
std::string Rebuild(const WpdAgentV2Response& response, const std::vector<std::string>& aliases) {
    if (!response.success) {
        return BuildWpdAgentV2Rejection(
            *WpdAgentV2RejectionFromCode(response.result_code), response.request_id);
    }
    if (const auto* hello = std::get_if<WpdAgentV2HelloPayload>(&response.payload)) {
        return BuildWpdAgentV2HelloResponse(response.request_id, *hello);
    }
    if (const auto* state = std::get_if<WpdAgentV2StatePayload>(&response.payload)) {
        return BuildWpdAgentV2StateResponse(response.request_id, *state, aliases);
    }
    if (const auto* press = std::get_if<WpdAgentV2PressPayload>(&response.payload)) {
        return BuildWpdAgentV2PressResponse(response.request_id, *press);
    }
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&response.payload)) {
        return BuildWpdAgentV2FrameResponse(
            response.request_id, frame->camera_alias, frame->frame_number, frame->width,
            frame->height, frame->jpeg);
    }
    if (const auto* composite = std::get_if<WpdAgentV2CompositeFramePayload>(&response.payload)) {
        return BuildWpdAgentV2CompositeFrameResponse(
            response.request_id, composite->frame_number, composite->placement_serial,
            composite->width, composite->height, composite->jpeg);
    }
    return {};
}

// The values of a request that a refusal must not repeat.
std::vector<std::string> EchoNeedles(const std::string& request) {
    std::vector<std::string> needles;
    try {
        const JsonValue root = ParseJson(request);
        const auto payload = root.object.find("payload");
        if (payload == root.object.end() || payload->second.kind != JsonKind::object) return needles;
        for (const char* key : {"cameraAlias", "direction", "size", "seenSerial", "pressId"}) {
            const auto found = payload->second.object.find(key);
            if (found == payload->second.object.end()) continue;
            // A number (the serial) is not looked for: it is a short run of digits that any text has.
            if (found->second.kind == JsonKind::string) needles.push_back("\"" + found->second.string + "\"");
        }
    } catch (const std::exception&) {
    }
    return needles;
}

// What the answer of a case must match: the request that was sent (the press, the camera) and the registered cameras.
WpdAgentV2ResponseExpectation ExpectationOfCase(
    const FixtureCase& item, const Outcome& outcome, const std::string& request,
    const std::vector<std::string>& aliases) {
    using Expectation = WpdAgentV2ResponseExpectation;
    if (!outcome.success) return Expectation::ForRefusal(outcome.request_id);
    const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(request, aliases);
    CheckNamed(parsed.ok, item.id, "an accepted case has a request that is read");
    const WpdAgentV2Request& sent = parsed.request;
    switch (sent.operation) {
    case WpdAgentV2Operation::Hello: return Expectation::ForHello(outcome.request_id, aliases);
    case WpdAgentV2Operation::State: return Expectation::ForState(outcome.request_id, aliases);
    case WpdAgentV2Operation::Press: {
        WpdAgentV2PressPayload press;
        press.press = sent.press;
        press.press_id = sent.press_id;
        press.camera_alias = sent.camera_alias;
        press.direction = sent.direction;
        press.size = sent.size;
        press.seen_serial = sent.seen_serial;
        return Expectation::ForPress(outcome.request_id, press);
    }
    case WpdAgentV2Operation::Frame:
        return Expectation::ForFrame(outcome.request_id, sent.camera_alias, aliases);
    case WpdAgentV2Operation::CompositeFrame: return Expectation::ForCompositeFrame(outcome.request_id);
    }
    return Expectation::ForRefusal(outcome.request_id);
}

void CheckFixtureCase(const Fixtures& fixtures, const FixtureCase& item) {
    const std::string& group = item.id;

    // Cases that must run first on the same Agent.
    WpdAgentV2PressLedger ledger;
    for (const std::string& earlier_id : item.after) {
        const FixtureCase* earlier = CaseById(fixtures, earlier_id);
        CheckNamed(earlier != nullptr, group, "an 'after' case exists");
        if (earlier == nullptr) continue;
        const Outcome before = Judge(
            earlier->precondition, ledger, RequestText(fixtures, *earlier), fixtures.aliases);
        CheckNamed(before.success == (earlier->kind == "accept"), group,
                   "an 'after' case has its own expected kind");
    }

    const std::string request = RequestText(fixtures, item);
    const Outcome outcome = Judge(item.precondition, ledger, request, fixtures.aliases);
    CheckNamed(outcome.code == item.result_code, group, "judged code is the index code");
    CheckNamed(outcome.success == (item.kind == "accept"), group, "judged kind is the index kind");

    // The request, when it can be read, is written back to the same bytes.
    if (item.request_file.has_value()) {
        const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(request, fixtures.aliases);
        if (parsed.ok) {
            const std::string written = BuildWpdAgentV2Request(parsed.request);
            CheckNamed(written == Compact(request), group,
                       "request round trip equals the sample byte for byte");
            CheckNamed(BuildWpdAgentV2Request(parsed.request) == written, group,
                       "the request is written the same way twice");
        }
    }

    // The response file: read strictly, same facts as the judgement, and written
    // again by the builders to the same bytes.
    const std::string response_text = ReadFixture(fixtures, item.response_file);
    const WpdAgentV2ResponseExpectation expectation = ExpectationOfCase(item, outcome, request, fixtures.aliases);
    const WpdAgentV2ResponseParse read = ParseWpdAgentV2Response(response_text, expectation);
    CheckNamed(read.ok, group, "response file is accepted by the strict reader");
    if (!read.ok) {
        std::cerr << "  violation: " << read.violation << '\n';
        return;
    }
    CheckNamed(read.response.success == outcome.success, group, "response success flag");
    CheckNamed(read.response.result_code == item.result_code, group, "response result code");
    CheckNamed(read.response.request_id == outcome.request_id, group, "response request id");
    CheckNamed(response_text.size() <= kWpdAgentMaxResponseBytes, group, "response within limit");

    const std::string rebuilt = Rebuild(read.response, fixtures.aliases);
    CheckNamed(!rebuilt.empty(), group, "response is rebuilt");
    CheckNamed(rebuilt == Compact(response_text), group,
               "rebuilt response equals the sample byte for byte");
    CheckNamed(!ResponseHasLeak(response_text), group, "sample response has no path or identifier");
    CheckNamed(!ResponseHasLeak(rebuilt), group, "rebuilt response has no path or identifier");
    CheckNamed(ParseWpdAgentV2Response(rebuilt, expectation).ok, group,
               "rebuilt response is accepted by the strict reader");

    if (!read.response.success) {
        const auto& refusal = std::get<WpdAgentRefusalPayload>(read.response.payload);
        const auto rejection = WpdAgentV2RejectionFromCode(item.result_code);
        CheckNamed(rejection.has_value() &&
                       refusal.detail == WpdAgentV2RejectionDetail(*rejection),
                   group, "refusal sentence is the fixed sentence of the code");
        // A refusal does not repeat anything the request carried.
        for (const std::string& needle : EchoNeedles(request)) {
            CheckNamed(response_text.find(needle) == std::string::npos, group,
                       "the refusal does not repeat a value of the request: " + needle);
            CheckNamed(rebuilt.find(needle) == std::string::npos, group,
                       "the rebuilt refusal does not repeat a value of the request: " + needle);
        }
    }
}

// The reading order of a document, and the rules the document gives about the
// samples themselves (what the Agent will have to word the same way).
void CheckSampleStructure(const Fixtures& fixtures) {
    std::string none_text;
    std::vector<std::uint8_t> frame_jpeg;
    std::vector<std::uint8_t> composite_jpeg;
    for (const FixtureCase& item : fixtures.cases) {
        if (item.kind != "accept" && item.result_code != "CompositeFrameUnavailable" &&
            item.result_code != "LiveViewFrameUnavailable") {
            continue;
        }
        const std::string answer = ReadFixture(fixtures, item.response_file);
        const WpdAgentV2ResponseParse read =
            ParseWpdAgentV2Response(answer, ExpectationOfAnswer(answer, fixtures.aliases));
        if (!read.ok) continue;
        if (const auto* hello = std::get_if<WpdAgentV2HelloPayload>(&read.response.payload)) {
            CheckNamed(hello->cameras == fixtures.aliases, item.id, "hello lists the registered aliases");
            CheckNamed(hello->movable_cameras == fixtures.movable_aliases, item.id,
                       "hello lists the movable aliases of the index");
            CheckNamed(!hello->cameras.empty() && hello->cameras.front() == "CAM-A", item.id,
                       "the reference camera is the first alias");
            std::vector<std::string> direction_names;
            for (const auto direction : kWpdAgentV2Directions) {
                direction_names.emplace_back(WpdAgentV2DirectionName(direction));
            }
            CheckNamed(direction_names == fixtures.directions, item.id, "the direction table is the index table");
            std::vector<std::string> size_names;
            for (const auto& size : hello->sizes) size_names.emplace_back(WpdAgentV2StepSizeName(size.size));
            CheckNamed(size_names == fixtures.sizes, item.id, "the size table is the index table");
        }
        if (const auto* state = std::get_if<WpdAgentV2StatePayload>(&read.response.payload)) {
            const auto& composite = state->composite;
            const auto has_kind = [&composite](std::string_view kind) {
                return std::any_of(composite.rows.begin(), composite.rows.end(),
                                   [kind](const WpdAgentV2CompositeRow& row) { return row.kind == kind; });
            };
            CheckNamed(composite.rows.front().kind == "unconfirmed", item.id, "the first row is the unconfirmed row");
            for (const auto& row : composite.rows) {
                CheckNamed(!WpdAgentV2TextMentionsCameraAlias(row.text), item.id, "a band row does not name an alias");
            }
            {
                std::vector<std::string> movable;
                for (const auto& camera : state->step_cameras) {
                    movable.push_back(camera.alias);
                    CheckNamed(!camera.text.empty() && !WpdAgentV2TextMentionsCameraAlias(camera.text), item.id,
                               "a movable camera has a position word that does not name an alias");
                }
                CheckNamed(movable == fixtures.movable_aliases, item.id,
                           "state lists the movable aliases of the index");
            }
            for (const auto& entry : state->level) {
                CheckNamed(!WpdAgentV2TextMentionsCameraAlias(entry.text), item.id, "a level row does not name an alias");
                CheckNamed(IsWpdAgentV2NonEmptyText(entry.position), item.id,
                           "a level position is not empty and does not name an alias");
                CheckNamed(entry.text.find(entry.position) == std::string::npos, item.id,
                           "the level text does not carry the position word");
            }
            for (const auto& press : state->presses) {
                CheckNamed(!WpdAgentV2TextMentionsCameraAlias(press.reason), item.id, "a reason does not name an alias");
            }
            CheckNamed(!has_kind("seamCalibration"), item.id, "there is no calibration seam row in stage 2");
            CheckNamed(has_kind("seamStill") == (state->placement.source != WpdAgentV2PlacementSource::None), item.id,
                       "the still seam row says it is not taken yet, once the condition is read");
            CheckNamed(has_kind("seamVideo") == (composite.status != WpdAgentV2CompositeStatus::Unavailable),
                       item.id, "the video seam row is there exactly when a picture is");
            CheckNamed(has_kind("status") == (composite.status != WpdAgentV2CompositeStatus::Drawn) ||
                           item.id == "state-live-hand-refused" || item.id == "state-live-stepped",
                       item.id, "a status row says why the picture is missing or old");
            if (state->placement.source == WpdAgentV2PlacementSource::Manual) {
                CheckNamed(state->placement.serial >= 1U, item.id, "a hand-moved placement has a serial");
            }
            for (const auto& entry : state->level) {
                if (entry.mark != WpdAgentV2LevelMark::None) continue;
                if (none_text.empty()) none_text = entry.text;
                CheckNamed(entry.text == none_text, item.id, "the none level text is one fixed sentence");
                CheckNamed(entry.text.find_first_of("0123456789") == std::string::npos, item.id,
                           "the none level text has no number");
                CheckNamed(!WpdAgentV2TextMentionsCameraAlias(entry.text), item.id,
                           "the none level text does not name an alias");
                for (const char* word : {"平行", "水平です", "合って", "通った", "\xE2\x86\x90", "\xE2\x86\x92",
                                         "\xE2\x86\x91", "\xE2\x86\x93"}) {
                    CheckNamed(entry.text.find(word) == std::string::npos, item.id,
                               "the none level text does not say parallel, level, passed or give a direction");
                }
            }
            for (const auto& press : state->presses) {
                if (press.press == WpdAgentV2Press::StepPosition && item.id == "state-live") {
                    CheckNamed(press.allowed, item.id, "a step is allowed while the live runs");
                }
            }
        }
        if (const auto* frame = std::get_if<WpdAgentFramePayload>(&read.response.payload)) {
            frame_jpeg = frame->jpeg;
        }
        if (const auto* composite = std::get_if<WpdAgentV2CompositeFramePayload>(&read.response.payload)) {
            composite_jpeg = composite->jpeg;
            CheckNamed(composite->frame_number == 12U && composite->placement_serial == 2U, item.id,
                       "the composite frame matches the stepped state");
        }
    }
    Check(!none_text.empty(), "the samples hold a none level text");
    Check(!frame_jpeg.empty() && frame_jpeg == composite_jpeg,
          "the frame sample and the composite frame sample hold the same picture");
    // The JPEG carries no application data beyond the JFIF one (no EXIF, no
    // colour profile, no comment).
    for (std::size_t index = 2; index + 1 < composite_jpeg.size();) {
        if (composite_jpeg[index] != 0xFFU) break;
        const std::uint8_t marker = composite_jpeg[index + 1];
        if (marker == 0xDA) break;
        CheckNamed(marker != 0xE1 && marker != 0xE2 && marker != 0xFE && marker != 0xED, "the picture",
                   "the picture has no EXIF, profile, comment or other application data");
        const std::size_t length = (static_cast<std::size_t>(composite_jpeg[index + 2]) << 8U) |
                                   composite_jpeg[index + 3];
        index += 2 + length;
    }
}

void TestFixtureDirectory(const Fixtures& fixtures) {
    Check(fixtures.cases.size() == 38, "index has 38 cases");
    Check(fixtures.aliases == std::vector<std::string>({"CAM-A", "CAM-B"}),
          "index registers CAM-A and CAM-B");
    Check(fixtures.movable_aliases == std::vector<std::string>({"CAM-B"}),
          "index lists CAM-B as the movable camera");
    Check(IsValidWpdAgentAliasList(fixtures.aliases), "registered aliases are a valid list");
    Check(std::count_if(fixtures.cases.begin(), fixtures.cases.end(),
                        [](const FixtureCase& item) { return item.kind == "accept"; }) == 16,
          "index has 16 accepted cases");
    Check(std::count_if(fixtures.cases.begin(), fixtures.cases.end(),
                        [](const FixtureCase& item) { return item.kind == "refuse"; }) == 22,
          "index has 22 refused cases");
    Check(!fixtures.refusal_details_file.empty(), "index names the refusal sentence list");

    std::set<std::string> referenced{"index.json", "README.md", fixtures.refusal_details_file};
    std::set<std::string> ids;
    for (const FixtureCase& item : fixtures.cases) {
        Check(ids.insert(item.id).second, "case ids are unique");
        referenced.insert(item.response_file);
        if (item.request_file.has_value()) referenced.insert(*item.request_file);
        if (item.synthesis.has_value()) referenced.insert(item.synthesis->from);
    }
    for (const FixtureCase& item : fixtures.v1_codec_cases) {
        referenced.insert(item.response_file);
        if (item.request_file.has_value()) referenced.insert(*item.request_file);
    }
    for (const auto& entry : std::filesystem::directory_iterator(fixtures.directory)) {
        const std::string name = entry.path().filename().string();
        CheckNamed(referenced.contains(name), "fixture directory", "file is referenced: " + name);
    }
    for (const FixtureCase& item : fixtures.cases) CheckFixtureCase(fixtures, item);
    CheckSampleStructure(fixtures);

    // Every press, operation and refusal code of the document has a sample.
    std::set<std::string> codes;
    std::set<std::string> operations;
    for (const FixtureCase& item : fixtures.cases) {
        codes.insert(item.result_code);
        operations.insert(item.operation);
    }
    for (const char* code : {"AgentHello", "AgentState", "PressAccepted", "LiveFrame", "CompositeFrame",
                             "RequestTooLarge", "UnexpectedField", "InvalidFieldType",
                             "WpdDualProtocolRequired", "UnsupportedOperation", "UnknownPress",
                             "UnknownCameraAlias", "PressAlreadySeen", "PressNotAllowed",
                             "LiveViewFrameUnavailable", "CompositeFrameUnavailable",
                             "CameraNotMovable", "UnknownDirection", "UnknownStepSize"}) {
        CheckNamed(codes.contains(code), "samples", std::string("a sample has the code ") + code);
    }
    for (const char* operation : {"hello", "state", "press", "frame", "compositeFrame"}) {
        CheckNamed(operations.contains(operation), "samples", std::string("a sample has the operation ") + operation);
    }
}

// The one fixed sentence of each of the 21 refusal codes. Seven of the codes have no refusal sample, so this list
// is what keeps the C++ table and the C# table the same text. The C# tests read the same file.
void TestRefusalDetailTable(const Fixtures& fixtures) {
    const JsonValue list = ParseJson(ReadFixture(fixtures, fixtures.refusal_details_file));
    const auto found = list.object.find("refusals");
    Check(found != list.object.end() && found->second.kind == JsonKind::array, "the refusal list is an array");
    if (found == list.object.end() || found->second.kind != JsonKind::array) return;
    const auto& rows = found->second.array;
    Check(rows.size() == kWpdAgentV2Rejections.size(), "the refusal list has one row for each code of the table");
    std::set<std::string> codes;
    for (std::size_t index = 0; index < rows.size() && index < kWpdAgentV2Rejections.size(); ++index) {
        const std::string code = StringOf(rows[index], "code");
        const std::string detail = StringOf(rows[index], "detail");
        Check(codes.insert(code).second, "the refusal list names a code once");
        CheckNamed(code == kWpdAgentV2Rejections[index].code, code, "the refusal list keeps the order of the table");
        CheckNamed(detail == kWpdAgentV2Rejections[index].detail, code, "the table sentence is the one of the list");
        const auto rejection = WpdAgentV2RejectionFromCode(code);
        CheckNamed(rejection.has_value() && WpdAgentV2RejectionDetail(*rejection) == detail, code,
                   "the sentence the builder writes is the one of the list");
    }
    // Every refusal answer of the samples carries the sentence of its code.
    for (const FixtureCase& item : fixtures.cases) {
        if (item.kind != "refuse") continue;
        const auto rejection = WpdAgentV2RejectionFromCode(item.result_code);
        CheckNamed(rejection.has_value(), item.id, "the refusal sample has a known code");
        if (!rejection.has_value()) continue;
        const JsonValue answer = ParseJson(ReadFixture(fixtures, item.response_file));
        CheckNamed(StringOf(answer.object.at("payload"), "detail") ==
                       std::string(WpdAgentV2RejectionDetail(*rejection)),
                   item.id, "the refusal answer carries the sentence of its code");
    }
}

// ---------------------------------------------------------------------------
// The v1 codec and the v2 codec refuse each other
// ---------------------------------------------------------------------------

std::string SchemaOf(const std::string& json) { return StringOf(ParseJson(json), "schemaVersion"); }

void TestV1CodecRefusesV2(const Fixtures& fixtures) {
    // The v1 codec is the real one (wpd_camera_agent_protocol.hpp), not a stand-in.
    for (const FixtureCase& item : fixtures.cases) {
        const std::string request = RequestText(fixtures, item);
        const std::string group = "v1 codec / " + item.id;
        const WpdAgentRequestParse v1 = ParseWpdAgentRequest(request, fixtures.aliases);

        if (request.size() > kWpdAgentMaxRequestBytes) {
            // Too large for either version: not parsed at all.
            CheckNamed(!v1.ok && v1.rejection == WpdAgentRejection::RequestTooLarge, group, "too large for v1 as well");
            CheckNamed(v1.request_id == "rejected", group, "the v1 answer carries the rejected id");
            continue;
        }
        const std::string schema = SchemaOf(request);
        if (schema != kWpdAgentV2SchemaVersion) {
            // A v1 envelope: handled below, one by one (a v1 hello is a real v1 request).
            continue;
        }
        // The v1 protocol identity check refuses the v2 schema, with the request's own id.
        CheckNamed(!v1.ok, group, "the v1 codec refuses the request");
        if (v1.ok) continue;
        CheckNamed(v1.rejection == WpdAgentRejection::WpdDualProtocolRequired, group,
                   "a v2 request is refused as WpdDualProtocolRequired");
        CheckNamed(v1.request_id == StringOf(ParseJson(request), "requestId"), group,
                   "the v1 answer carries the request's own id");
        const std::string answer = BuildWpdAgentRejection(v1.rejection, v1.request_id);
        const WpdAgentResponseParse read = ParseWpdAgentResponse(answer);
        CheckNamed(read.ok && !read.response.success &&
                       read.response.result_code == "WpdDualProtocolRequired",
                   group, "the v1 answer is a v1 refusal");
    }

    // The sample of what the v1 codec answers is the v1 codec's own answer.
    for (const FixtureCase& item : fixtures.v1_codec_cases) {
        const std::string group = "v1 codec sample / " + item.id;
        const std::string request = ReadFixture(fixtures, *item.request_file);
        const WpdAgentRequestParse v1 = ParseWpdAgentRequest(request, fixtures.aliases);
        CheckNamed(!v1.ok && WpdAgentRejectionCode(v1.rejection) == item.result_code, group,
                   "the v1 codec gives the code of the sample");
        const std::string answer = BuildWpdAgentRejection(v1.rejection, v1.request_id);
        CheckNamed(answer == Compact(ReadFixture(fixtures, item.response_file)), group,
                   "the v1 answer equals the sample byte for byte");
    }

    // Every v2 response is not a v1 response either.
    for (const FixtureCase& item : fixtures.cases) {
        const std::string group = "v1 reader / " + item.id;
        const WpdAgentResponseParse read = ParseWpdAgentResponse(ReadFixture(fixtures, item.response_file));
        CheckNamed(!read.ok, group, "the v1 reader refuses the v2 response");
    }
    const WpdAgentResponseParse v1_answer =
        ParseWpdAgentResponse(ReadFixture(fixtures, "v1-codec-refuses-v2-hello.response.json"));
    Check(v1_answer.ok && !v1_answer.response.success &&
              v1_answer.response.result_code == "WpdDualProtocolRequired",
          "the v1 answer to a v2 hello is a v1 refusal");
    // ... and the v2 reader does not take the v1 refusal as a v2 answer: this is
    // how a v2 client learns that it talks to a stage 1 Agent.
    const std::string v1_refusal = ReadFixture(fixtures, "v1-codec-refuses-v2-hello.response.json");
    const WpdAgentV2ResponseParse v2_reading =
        ParseWpdAgentV2Response(v1_refusal, ExpectationOfAnswer(v1_refusal, fixtures.aliases));
    Check(!v2_reading.ok, "the v2 reader does not take the v1 refusal as a v2 answer");
    Check(v2_reading.violation == "the envelope is not the WPD dual v2 envelope",
          "the v1 refusal is refused as another agreement, not for the expectation");

    // The v1 envelope with a stage 2 press or operation: the v1 codec refuses it by its own rules.
    {
        const std::string step = ReadFixture(fixtures, "refuse-v1-schema-step.request.json");
        const WpdAgentRequestParse v1 = ParseWpdAgentRequest(step, fixtures.aliases);
        Check(!v1.ok && v1.rejection == WpdAgentRejection::UnexpectedField,
              "a v1 envelope with the six StepPosition fields is refused by v1 (fields of the press)");
        const std::string composite = ReadFixture(fixtures, "refuse-v1-schema-composite-frame.request.json");
        const WpdAgentRequestParse v1_composite = ParseWpdAgentRequest(composite, fixtures.aliases);
        Check(!v1_composite.ok && v1_composite.rejection == WpdAgentRejection::UnsupportedOperation,
              "a v1 envelope with compositeFrame is refused by v1 (operation)");
        const std::string plain_step =
            "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,\"marker\":\"WpdDual\","
            "\"requestId\":\"r-1\",\"operation\":\"press\",\"payload\":{\"press\":\"StepPosition\","
            "\"pressId\":\"abababababababababababababababab\"}}";
        const WpdAgentRequestParse v1_plain = ParseWpdAgentRequest(plain_step, fixtures.aliases);
        Check(!v1_plain.ok && v1_plain.rejection == WpdAgentRejection::UnknownPress,
              "a v1 envelope with a StepPosition of the v1 press fields is an unknown press for v1");
        // The v2 codec refuses each of them at the protocol identity check.
        for (const std::string* text : {&step, &composite, &plain_step}) {
            const WpdAgentV2RequestParse v2 = ParseWpdAgentV2Request(*text, fixtures.aliases);
            Check(!v2.ok && v2.rejection == WpdAgentV2Rejection::WpdDualProtocolRequired,
                  "the v2 codec refuses a v1 envelope as WpdDualProtocolRequired");
        }
        // And the v1 hello, which v1 does accept, is refused by v2.
        const std::string v1_hello = ReadFixture(fixtures, "refuse-v1-schema-hello.request.json");
        Check(ParseWpdAgentRequest(v1_hello, fixtures.aliases).ok, "the v1 hello sample is a real v1 request");
        const WpdAgentV2RequestParse v2_hello = ParseWpdAgentV2Request(v1_hello, fixtures.aliases);
        Check(!v2_hello.ok && v2_hello.rejection == WpdAgentV2Rejection::WpdDualProtocolRequired,
              "the v2 codec refuses the v1 hello");
    }
}

void TestV2CodecRefusesV1Samples(const std::filesystem::path& v1_directory) {
    const auto index_text = ReadFile(v1_directory / "index.json");
    Check(index_text.has_value(), "the v1 samples can be read");
    if (!index_text.has_value()) return;
    const JsonValue index = ParseJson(*index_text);
    const std::vector<std::string> aliases = StringsOf(index, "registeredAliases");
    std::size_t requests = 0;
    std::size_t responses = 0;
    for (const auto& entry : index.object.at("cases").array) {
        const std::string id = StringOf(entry, "id");
        if (entry.object.contains("request")) {
            const auto text = ReadFile(v1_directory / StringOf(entry, "request"));
            Check(text.has_value(), "a v1 request sample can be read");
            if (!text.has_value()) continue;
            const WpdAgentV2RequestParse v2 = ParseWpdAgentV2Request(*text, aliases);
            CheckNamed(!v2.ok, "v2 codec / v1 request", id);
            // Every v1 request has the v1 schema, so the v2 identity check is the first to refuse
            // (a request that is broken earlier is refused earlier, by the same rules as v1).
            if (SchemaOf(*text) == kWpdAgentSchemaVersion &&
                StringOf(entry, "kind") == "accept") {
                CheckNamed(v2.rejection == WpdAgentV2Rejection::WpdDualProtocolRequired,
                           "v2 codec / v1 request", id + " is refused as WpdDualProtocolRequired");
            }
            ++requests;
        }
        const auto response = ReadFile(v1_directory / StringOf(entry, "response"));
        Check(response.has_value(), "a v1 response sample can be read");
        if (!response.has_value()) continue;
        CheckNamed(!ParseWpdAgentV2Response(*response, ExpectationOfAnswer(*response, {"CAM-A", "CAM-B"})).ok,
                   "v2 reader / v1 response", id);
        ++responses;
    }
    Check(requests >= 10 && responses >= 15, "the v1 samples were read");
}

// ---------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kPressId = "0123456789abcdef0123456789abcdef";

std::string Req(
    std::string_view id_json, std::string_view operation_json, std::string_view payload_json) {
    std::string text = "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"simulation\":false,"
                       "\"marker\":\"WpdDual\",\"requestId\":";
    text += id_json;
    text += ",\"operation\":";
    text += operation_json;
    text += ",\"payload\":";
    text += payload_json;
    text += "}";
    return text;
}

std::string StepPayload(
    std::string_view press, std::string_view alias, std::string_view direction,
    std::string_view size, std::string_view seen_serial) {
    std::string text = "{\"press\":" + std::string(press) + ",\"pressId\":\"" + kPressId + "\"";
    text += ",\"cameraAlias\":" + std::string(alias);
    text += ",\"direction\":" + std::string(direction);
    text += ",\"size\":" + std::string(size);
    text += ",\"seenSerial\":" + std::string(seen_serial) + "}";
    return text;
}

std::string StepReq(
    std::string_view alias, std::string_view direction, std::string_view size,
    std::string_view seen_serial) {
    return Req("\"r-1\"", "\"press\"",
               StepPayload("\"StepPosition\"", alias, direction, size, seen_serial));
}

std::string Nested(int levels) {
    std::string text;
    for (int index = 0; index < levels; ++index) text += "{\"a\":";
    text += "1";
    for (int index = 0; index < levels; ++index) text += "}";
    return text;
}

void ExpectRefused(
    std::string_view name, const std::string& json, WpdAgentV2Rejection rejection,
    std::string_view request_id) {
    const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(json, kAliases);
    CheckNamed(!parsed.ok, name, "is refused");
    CheckNamed(parsed.rejection == rejection, name, "has the expected code");
    CheckNamed(parsed.request_id == request_id, name, "answers with the expected request id");
}

void ExpectAccepted(std::string_view name, const std::string& json) {
    const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(json, kAliases);
    CheckNamed(parsed.ok, name, "is accepted");
}

void TestRequestStages() {
    using R = WpdAgentV2Rejection;
    const std::string good_state = Req("\"r-1\"", "\"state\"", "{}");
    ExpectAccepted("hello", Req("\"r-1\"", "\"hello\"", "{}"));
    ExpectAccepted("state", good_state);
    ExpectAccepted("compositeFrame", Req("\"r-1\"", "\"compositeFrame\"", "{}"));
    ExpectAccepted("frame", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A\"}"));
    ExpectAccepted("StartLive", Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"pressId\":\"" + kPressId + "\"}"));
    ExpectAccepted("StopLive", Req("\"r-1\"", "\"press\"", "{\"press\":\"StopLive\",\"pressId\":\"" + kPressId + "\"}"));
    ExpectAccepted("StepPosition", StepReq("\"CAM-B\"", "\"left\"", "\"fine\"", "0"));
    // The codec reads the form of the alias against the list; the reference camera
    // is judged afterwards (CameraNotMovable), with the id remembered.
    ExpectAccepted("StepPosition of the reference camera is a matter of the step target rule",
                   StepReq("\"CAM-A\"", "\"left\"", "\"fine\"", "0"));

    // 0. Too large.
    ExpectRefused("65537 bytes", good_state + std::string(65'537 - good_state.size(), ' '), R::RequestTooLarge, "rejected");
    ExpectAccepted("65536 bytes", good_state + std::string(65'536 - good_state.size(), ' '));
    ExpectRefused("empty", "", R::MalformedEnvelope, "rejected");

    // 1. Not JSON, not an object, too deep, not strict.
    ExpectRefused("not json", "not json", R::MalformedEnvelope, "rejected");
    ExpectRefused("an array", "[]", R::MalformedEnvelope, "rejected");
    ExpectRefused("trailing text", good_state + " x", R::MalformedEnvelope, "rejected");
    ExpectRefused("trailing comma", "{\"a\":1,}", R::MalformedEnvelope, "rejected");
    ExpectRefused("comment", "{/*x*/}", R::MalformedEnvelope, "rejected");
    ExpectRefused("duplicate key",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\"}",
                  R::MalformedEnvelope, "rejected");
    ExpectRefused("33 levels deep", Nested(33), R::MalformedEnvelope, "rejected");
    ExpectRefused("deep payload",
                  Req("\"r-1\"", "\"state\"", "{\"deep\":" + Nested(32) + "}"), R::MalformedEnvelope, "rejected");

    // 2 and 3. Envelope fields and types.
    ExpectRefused("missing field", "{\"requestId\":\"r-1\"}", R::UnexpectedField, "r-1");
    ExpectRefused("extra field",
                  good_state.substr(0, good_state.size() - 1) + ",\"extra\":1}", R::UnexpectedField, "r-1");
    ExpectRefused("a v1 field name, no operation",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"simulation\":false,\"marker\":\"WpdDual\","
                  "\"requestId\":\"r-1\",\"payload\":{}}",
                  R::UnexpectedField, "r-1");
    ExpectRefused("type: simulation", Req("\"r-1\"", "\"state\"", "{}").replace(
                      Req("\"r-1\"", "\"state\"", "{}").find("false"), 5, "0"),
                  R::InvalidFieldType, "r-1");
    ExpectRefused("type: payload array", Req("\"r-1\"", "\"state\"", "[]"), R::InvalidFieldType, "r-1");
    ExpectRefused("type: operation", Req("\"r-1\"", "5", "{}"), R::InvalidFieldType, "r-1");
    ExpectRefused("type: request id", Req("5", "\"state\"", "{}"), R::InvalidFieldType, "rejected");

    // 4. Protocol identity.
    const auto with_schema = [&good_state](std::string_view schema) {
        std::string text = good_state;
        const std::string current = "a0.camera-agent.wpd-dual.v2";
        text.replace(text.find(current), current.size(), schema);
        return text;
    };
    ExpectRefused("schema v1", with_schema("a0.camera-agent.wpd-dual.v1"), R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("schema v3", with_schema("a0.camera-agent.wpd-dual.v3"), R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("schema case", with_schema("A0.camera-agent.wpd-dual.v2"), R::WpdDualProtocolRequired, "r-1");
    {
        std::string text = good_state;
        text.replace(text.find("false"), 5, "true");
        ExpectRefused("simulation true", text, R::WpdDualProtocolRequired, "r-1");
        text = good_state;
        text.replace(text.find("WpdDual"), 7, "HardwareBinding");
        ExpectRefused("other marker", text, R::WpdDualProtocolRequired, "r-1");
    }

    // 5. Request id shape.
    ExpectRefused("empty request id", Req("\"\"", "\"state\"", "{}"), R::InvalidRequestId, "rejected");
    ExpectRefused("request id with a space", Req("\"a b\"", "\"state\"", "{}"), R::InvalidRequestId, "rejected");
    ExpectRefused("129 character request id", Req("\"" + std::string(129, 'a') + "\"", "\"state\"", "{}"),
                  R::InvalidRequestId, "rejected");
    ExpectAccepted("128 character request id", Req("\"" + std::string(128, 'a') + "\"", "\"state\"", "{}"));

    // 6. Operation (the payload is not looked at).
    ExpectRefused("unknown operation", Req("\"r-1\"", "\"rewind\"", "{\"x\":1}"), R::UnsupportedOperation, "r-1");
    ExpectRefused("operation case", Req("\"r-1\"", "\"CompositeFrame\"", "{}"), R::UnsupportedOperation, "r-1");
    ExpectRefused("operation of another version", Req("\"r-1\"", "\"snapshot\"", "{}"), R::UnsupportedOperation, "r-1");

    // 7. Payload fields of the operations without a press.
    ExpectRefused("hello payload field", Req("\"r-1\"", "\"hello\"", "{\"x\":1}"), R::UnexpectedField, "r-1");
    ExpectRefused("state payload field", Req("\"r-1\"", "\"state\"", "{\"x\":1}"), R::UnexpectedField, "r-1");
    ExpectRefused("compositeFrame payload field", Req("\"r-1\"", "\"compositeFrame\"", "{\"cameraAlias\":\"CAM-A\"}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("frame without alias", Req("\"r-1\"", "\"frame\"", "{}"), R::UnexpectedField, "r-1");
    ExpectRefused("frame extra", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A\",\"x\":1}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("frame alias type", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":5}"), R::InvalidFieldType, "r-1");
    ExpectRefused("frame alias case", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"cam-a\"}"),
                  R::UnknownCameraAlias, "r-1");
    ExpectRefused("frame alias not registered", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-C\"}"),
                  R::UnknownCameraAlias, "r-1");
    ExpectRefused("frame alias with a space", Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A \"}"),
                  R::UnknownCameraAlias, "r-1");

    // 7 and 8. Press name.
    ExpectRefused("press payload without press", Req("\"r-1\"", "\"press\"", "{\"pressId\":\"" + kPressId + "\"}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press payload empty", Req("\"r-1\"", "\"press\"", "{}"), R::UnexpectedField, "r-1");
    ExpectRefused("press name type", Req("\"r-1\"", "\"press\"", "{\"press\":5,\"pressId\":\"" + kPressId + "\"}"),
                  R::InvalidFieldType, "r-1");
    ExpectRefused("unknown press", Req("\"r-1\"", "\"press\"", "{\"press\":\"PauseLive\",\"pressId\":\"" + kPressId + "\"}"),
                  R::UnknownPress, "r-1");
    ExpectRefused("press name case", Req("\"r-1\"", "\"press\"", "{\"press\":\"stepposition\",\"pressId\":\"" + kPressId + "\"}"),
                  R::UnknownPress, "r-1");
    // The press name is judged before the fields of the press: an unknown press with extra fields is an unknown press.
    ExpectRefused("unknown press with extra fields",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"PauseLive\",\"pressId\":\"" + kPressId + "\",\"x\":1}"),
                  R::UnknownPress, "r-1");

    // 9. Fields of the press, then their types.
    ExpectRefused("StartLive extra field",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"pressId\":\"" + kPressId + "\",\"x\":1}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("StartLive with the step fields",
                  Req("\"r-1\"", "\"press\"", StepPayload("\"StartLive\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0")),
                  R::UnexpectedField, "r-1");
    ExpectRefused("StopLive with the step fields",
                  Req("\"r-1\"", "\"press\"", StepPayload("\"StopLive\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0")),
                  R::UnexpectedField, "r-1");
    ExpectRefused("StartLive without press id",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\"}"), R::UnexpectedField, "r-1");
    ExpectRefused("StepPosition with the two fields of StartLive",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StepPosition\",\"pressId\":\"" + kPressId + "\"}"),
                  R::UnexpectedField, "r-1");
    for (const char* missing : {"pressId", "cameraAlias", "direction", "size", "seenSerial"}) {
        JsonValue payload = ParseJson(StepPayload("\"StepPosition\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0"));
        payload.object.erase(missing);
        ExpectRefused(std::string("StepPosition without ") + missing, Req("\"r-1\"", "\"press\"", Serialize(payload)),
                      R::UnexpectedField, "r-1");
    }
    ExpectRefused("StepPosition extra field",
                  Req("\"r-1\"", "\"press\"",
                      StepPayload("\"StepPosition\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0")
                              .substr(0, StepPayload("\"StepPosition\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0").size() - 1) +
                          ",\"amount\":4}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press id type",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"pressId\":5}"), R::InvalidFieldType, "r-1");
    ExpectRefused("alias type", StepReq("5", "\"left\"", "\"fine\"", "0"), R::InvalidFieldType, "r-1");
    ExpectRefused("direction type", StepReq("\"CAM-B\"", "5", "\"fine\"", "0"), R::InvalidFieldType, "r-1");
    ExpectRefused("size type", StepReq("\"CAM-B\"", "\"left\"", "5", "0"), R::InvalidFieldType, "r-1");
    // seenSerial: a whole number, 0 to 2,147,483,647, written as a plain integer.
    ExpectAccepted("seenSerial 0", StepReq("\"CAM-B\"", "\"left\"", "\"fine\"", "0"));
    ExpectAccepted("seenSerial 7", StepReq("\"CAM-B\"", "\"left\"", "\"fine\"", "7"));
    ExpectAccepted("seenSerial 2147483647", StepReq("\"CAM-B\"", "\"left\"", "\"fine\"", "2147483647"));
    for (const char* bad : {"\"2\"", "2147483648", "4294967296", "-1", "1.5", "1.0", "1e1", "true", "null", "[]",
                            "99999999999"}) {
        ExpectRefused(std::string("seenSerial ") + bad, StepReq("\"CAM-B\"", "\"left\"", "\"fine\"", bad),
                      R::InvalidFieldType, "r-1");
    }
    // A type error is found before a value error.
    ExpectRefused("type before value",
                  Req("\"r-1\"", "\"press\"",
                      "{\"press\":\"StepPosition\",\"pressId\":\"ZZ\",\"cameraAlias\":\"cam-b\",\"direction\":\"north\","
                      "\"size\":\"huge\",\"seenSerial\":\"x\"}"),
                  R::InvalidFieldType, "r-1");

    // 10. Values, in this order: press id, alias, direction, size.
    ExpectRefused("press id upper case",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"pressId\":\"0123456789ABCDEF0123456789ABCDEF\"}"),
                  R::InvalidPressId, "r-1");
    ExpectRefused("press id all zero",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StopLive\",\"pressId\":\"" + std::string(32, '0') + "\"}"),
                  R::InvalidPressId, "r-1");
    ExpectRefused("press id short",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StopLive\",\"pressId\":\"abc\"}"), R::InvalidPressId, "r-1");
    ExpectRefused("step alias case", StepReq("\"cam-b\"", "\"left\"", "\"fine\"", "0"), R::UnknownCameraAlias, "r-1");
    ExpectRefused("step alias not registered", StepReq("\"CAM-C\"", "\"left\"", "\"fine\"", "0"), R::UnknownCameraAlias, "r-1");
    ExpectRefused("step alias with a trailing space", StepReq("\"CAM-B \"", "\"left\"", "\"fine\"", "0"),
                  R::UnknownCameraAlias, "r-1");
    for (const char* bad : {"forward", "Left", "LEFT", "rotatecw", "rotate", "", " left", "left "}) {
        ExpectRefused(std::string("direction '") + bad + "'",
                      StepReq("\"CAM-B\"", std::string("\"") + bad + "\"", "\"fine\"", "0"), R::UnknownDirection, "r-1");
    }
    for (const char* bad : {"medium", "Fine", "COARSE", "", "fine ", "Pixel", "pixels", "smallest"}) {
        ExpectRefused(std::string("size '") + bad + "'",
                      StepReq("\"CAM-B\"", "\"left\"", std::string("\"") + bad + "\"", "0"), R::UnknownStepSize, "r-1");
    }
    ExpectRefused("alias before direction", StepReq("\"cam-b\"", "\"north\"", "\"huge\"", "0"), R::UnknownCameraAlias, "r-1");
    ExpectRefused("direction before size", StepReq("\"CAM-B\"", "\"north\"", "\"huge\"", "0"), R::UnknownDirection, "r-1");
    {
        JsonValue payload = ParseJson(StepPayload("\"StepPosition\"", "\"cam-b\"", "\"north\"", "\"huge\"", "0"));
        payload.object["pressId"] = Str("nope");
        ExpectRefused("press id before alias", Req("\"r-1\"", "\"press\"", Serialize(payload)), R::InvalidPressId, "r-1");
    }

    // All six directions and all three sizes are read, in the table order.
    {
        std::size_t index = 0;
        for (const char* direction : {"left", "right", "up", "down", "rotateCcw", "rotateCw"}) {
            std::size_t size_index = 0;
            for (const char* size : {"fine", "coarse", "pixel"}) {
                const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(
                    StepReq("\"CAM-B\"", std::string("\"") + direction + "\"", std::string("\"") + size + "\"", "3"), kAliases);
                CheckNamed(parsed.ok && parsed.request.direction == kWpdAgentV2Directions[index] &&
                               parsed.request.size == kWpdAgentV2StepSizes[size_index] && parsed.request.seen_serial == 3U &&
                               parsed.request.camera_alias == "CAM-B" && parsed.request.press_id == kPressId,
                           "directions and sizes", std::string(direction) + " " + size);
                ++size_index;
            }
            ++index;
        }
    }

    // The request id of an answer: the request's own once it is read and well formed.
    {
        const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(
            "{\"requestId\":\"abc\"}", kAliases);
        Check(!parsed.ok && parsed.request_id == "abc", "a request with a readable id is answered with it");
    }

    // The step target rule.
    {
        WpdAgentV2Request step;
        step.operation = WpdAgentV2Operation::Press;
        step.press = WpdAgentV2Press::StepPosition;
        step.camera_alias = "CAM-A";
        Check(WpdAgentV2StepTargetRejection(step, kAliases) == WpdAgentV2Rejection::CameraNotMovable,
              "the reference camera (the first alias) is not movable");
        step.camera_alias = "CAM-B";
        Check(!WpdAgentV2StepTargetRejection(step, kAliases).has_value(), "another camera is movable");
        const std::vector<std::string> three{"CAM-C", "CAM-A", "CAM-B"};
        step.camera_alias = "CAM-C";
        Check(WpdAgentV2StepTargetRejection(step, three) == WpdAgentV2Rejection::CameraNotMovable,
              "the reference camera is the first alias of the list, not CAM-A by name");
        step.camera_alias = "CAM-A";
        Check(!WpdAgentV2StepTargetRejection(step, three).has_value(),
              "CAM-A is movable when it is not the first alias");
        step.press = WpdAgentV2Press::StartLive;
        step.camera_alias = "CAM-C";
        Check(!WpdAgentV2StepTargetRejection(step, three).has_value(),
              "a press other than StepPosition has no target");
    }
}

void TestRequestBuilder() {
    WpdAgentV2Request hello;
    hello.request_id = "r-1";
    hello.operation = WpdAgentV2Operation::Hello;
    Check(BuildWpdAgentV2Request(hello) == Req("\"r-1\"", "\"hello\"", "{}"), "hello request text");
    hello.operation = WpdAgentV2Operation::CompositeFrame;
    Check(BuildWpdAgentV2Request(hello) == Req("\"r-1\"", "\"compositeFrame\"", "{}"), "compositeFrame request text");

    WpdAgentV2Request step;
    step.request_id = "r-2";
    step.operation = WpdAgentV2Operation::Press;
    step.press = WpdAgentV2Press::StepPosition;
    step.press_id = kPressId;
    step.camera_alias = "CAM-B";
    step.direction = WpdAgentV2Direction::RotateCw;
    step.size = WpdAgentV2StepSize::Coarse;
    step.seen_serial = 41;
    const std::string written = BuildWpdAgentV2Request(step);
    Check(written == Req("\"r-2\"", "\"press\"",
                         StepPayload("\"StepPosition\"", "\"CAM-B\"", "\"rotateCw\"", "\"coarse\"", "41")),
          "step request text");
    const WpdAgentV2RequestParse parsed = ParseWpdAgentV2Request(written, kAliases);
    Check(parsed.ok && parsed.request.direction == WpdAgentV2Direction::RotateCw &&
              parsed.request.size == WpdAgentV2StepSize::Coarse && parsed.request.seen_serial == 41U,
          "the written step request is read back");

    const auto throws = [](auto&& callable) {
        try {
            callable();
        } catch (const WpdAgentBuildError&) {
            return true;
        }
        return false;
    };
    WpdAgentV2Request bad = step;
    bad.request_id = "bad id";
    Check(throws([&] { (void)BuildWpdAgentV2Request(bad); }), "a bad request id is not written");
    bad = step;
    bad.press_id = "0123456789ABCDEF0123456789ABCDEF";
    Check(throws([&] { (void)BuildWpdAgentV2Request(bad); }), "a bad press id is not written");
    bad = step;
    bad.camera_alias = "cam-b";
    Check(throws([&] { (void)BuildWpdAgentV2Request(bad); }), "a bad alias is not written");
    bad = step;
    bad.seen_serial = kWpdAgentV2MaxCounter + 1U;
    Check(throws([&] { (void)BuildWpdAgentV2Request(bad); }), "a seen serial out of range is not written");
    bad = step;
    bad.seen_serial = kWpdAgentV2MaxCounter;
    Check(!throws([&] { (void)BuildWpdAgentV2Request(bad); }), "the largest seen serial is written");
    WpdAgentV2Request frame;
    frame.request_id = "r-3";
    frame.operation = WpdAgentV2Operation::Frame;
    frame.camera_alias = "CAM-A";
    Check(BuildWpdAgentV2Request(frame) == Req("\"r-3\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A\"}"), "frame request text");
    frame.camera_alias.clear();
    Check(throws([&] { (void)BuildWpdAgentV2Request(frame); }), "a frame request without an alias is not written");
}

// ---------------------------------------------------------------------------
// The press id ledger
// ---------------------------------------------------------------------------

std::string IdOf(std::size_t number) {
    char text[33];
    std::snprintf(text, sizeof(text), "%032zx", number + 1);
    return std::string(text);
}

void TestPressLedger() {
    using Outcome = WpdAgentV2PressLedger::Outcome;
    using P = WpdAgentV2Press;
    {
        WpdAgentV2PressLedger ledger;
        Check(ledger.Remember(P::StartLive, kPressId) == Outcome::Fresh, "a new id is fresh");
        Check(ledger.Remember(P::StartLive, kPressId) == Outcome::AlreadySeen, "the same id is seen");
        Check(ledger.Remember(P::StopLive, kPressId) == Outcome::AlreadySeen,
              "an id is single-use across the presses");
        Check(ledger.Remember(P::StepPosition, kPressId) == Outcome::AlreadySeen,
              "an id of a control press is not accepted again for a step");
        Check(ledger.ControlSize() == 1U && ledger.StepSize() == 0U, "one control id is remembered");
        const std::string step_id = "abababababababababababababababab";
        Check(ledger.Remember(P::StepPosition, step_id) == Outcome::Fresh, "a step id is fresh");
        Check(ledger.Remember(P::StartLive, step_id) == Outcome::AlreadySeen,
              "an id of a step is not accepted again for a control press");
        Check(ledger.ControlSize() == 1U && ledger.StepSize() == 1U, "the two tables are separate");
        Check(ledger.Remember(P::StartLive, "0123456789ABCDEF0123456789ABCDEF") == Outcome::Invalid,
              "an upper case id is not an id (so it cannot hide a reuse)");
        Check(ledger.Remember(P::StepPosition, "") == Outcome::Invalid, "an empty id is not an id");
        Check(ledger.ControlSize() == 1U && ledger.StepSize() == 1U, "an invalid id is not remembered");
    }

    // The control table: StartLive is refused when it is full (fail closed), and a
    // StopLive is still judged, without being remembered.
    {
        WpdAgentV2PressLedger ledger;
        bool all_fresh = true;
        for (std::size_t index = 0; index < kWpdAgentV2ControlLedgerCapacity; ++index) {
            all_fresh = all_fresh &&
                ledger.Remember(index % 2 == 0 ? P::StartLive : P::StopLive, IdOf(index)) == Outcome::Fresh;
        }
        Check(all_fresh, "the control table takes its capacity");
        Check(ledger.ControlSize() == kWpdAgentV2ControlLedgerCapacity, "the control table is full");
        const std::string fresh_stop = IdOf(kWpdAgentV2ControlLedgerCapacity + 10U);
        Check(ledger.Remember(P::StartLive, IdOf(kWpdAgentV2ControlLedgerCapacity)) == Outcome::TableFull,
              "a new StartLive is refused when the control table is full");
        Check(ledger.Remember(P::StopLive, fresh_stop) == Outcome::FreshNotRemembered,
              "a new StopLive is still judged when the control table is full");
        Check(ledger.ControlSize() == kWpdAgentV2ControlLedgerCapacity,
              "a StopLive that was not remembered did not make room");
        Check(ledger.Remember(P::StopLive, fresh_stop) == Outcome::FreshNotRemembered,
              "a StopLive that was not remembered is judged again (stopping twice does no harm)");
        Check(ledger.Remember(P::StopLive, IdOf(0)) == Outcome::AlreadySeen,
              "a remembered id is still seen when the control table is full");
        // The step table is not touched by a full control table.
        Check(ledger.Remember(P::StepPosition, IdOf(100'000)) == Outcome::Fresh,
              "a step id is fresh when the control table is full");
    }

    // The step table is a table of its own: a long session of hand steps does not touch the control
    // table, and a full step table refuses only the steps and forgets nothing.
    {
        WpdAgentV2PressLedger ledger;
        bool all_fresh = true;
        for (std::size_t index = 0; index < kWpdAgentV2StepLedgerCapacity; ++index) {
            all_fresh = all_fresh && ledger.Remember(P::StepPosition, IdOf(index)) == Outcome::Fresh;
        }
        Check(all_fresh, "the step table takes its capacity");
        Check(ledger.StepSize() == kWpdAgentV2StepLedgerCapacity, "the step table is full");
        Check(ledger.ControlSize() == 0U, "step ids do not use the control table");
        Check(ledger.Remember(P::StepPosition, IdOf(kWpdAgentV2StepLedgerCapacity)) == Outcome::TableFull,
              "a new StepPosition is refused when the step table is full");
        Check(ledger.StepSize() == kWpdAgentV2StepLedgerCapacity, "a refused step id is not remembered");
        Check(ledger.Remember(P::StepPosition, IdOf(0)) == Outcome::AlreadySeen,
              "the oldest step id is still seen when the table is full (nothing is forgotten)");
        Check(ledger.Remember(P::StepPosition, IdOf(kWpdAgentV2StepLedgerCapacity - 1U)) == Outcome::AlreadySeen,
              "the newest step id is seen");
        Check(ledger.Remember(P::StartLive, IdOf(900'000)) == Outcome::Fresh &&
                  ledger.Remember(P::StopLive, IdOf(900'001)) == Outcome::Fresh,
              "the control presses are accepted when the step table is full");
        // The same id is not a fresh control press either.
        Check(ledger.Remember(P::StopLive, IdOf(5)) == Outcome::AlreadySeen,
              "a step id is not accepted again as a StopLive");
    }

    // More StepPosition presses than the old single table held (1,024): the live can still be stopped,
    // and a StartLive after that is judged by the session.
    {
        WpdAgentV2PressLedger ledger;
        bool all_fresh = true;
        for (std::size_t index = 0; index < 5'000U; ++index) {
            all_fresh = all_fresh && ledger.Remember(P::StepPosition, IdOf(index)) == Outcome::Fresh;
        }
        Check(all_fresh, "thousands of steps are not refused for the table");
        const std::string stop = "cdcdcdcdcdcdcdcdcdcdcdcdcdcdcdcd";
        Check(ledger.Remember(P::StopLive, stop) == Outcome::Fresh, "a StopLive after thousands of steps is judged");
        Check(ledger.Remember(P::StartLive, "bdbdbdbdbdbdbdbdbdbdbdbdbdbdbdbd") == Outcome::Fresh,
              "a StartLive after thousands of steps is judged");
    }

    // Through the stand-in of the session (the reference judge of this file), with the full tables:
    // a refused StepPosition is PressIdTableFull, a StopLive is judged, and a StopLive is allowed in
    // the states where the document allows it.
    {
        WpdAgentV2PressLedger ledger;
        for (std::size_t index = 0; index < kWpdAgentV2StepLedgerCapacity; ++index) {
            (void)ledger.Remember(P::StepPosition, IdOf(index));
        }
        for (std::size_t index = 0; index < kWpdAgentV2ControlLedgerCapacity; ++index) {
            (void)ledger.Remember(P::StartLive, IdOf(200'000U + index));
        }
        const auto press = [&](const char* name, const std::string& id, const char* precondition) {
            const std::string payload = std::string("{\"press\":\"") + name + "\",\"pressId\":\"" + id + "\"}";
            return Judge(precondition, ledger, Req("\"r-1\"", "\"press\"", payload), kAliases);
        };
        const auto stop = press("StopLive", IdOf(300'000U), "live");
        Check(stop.success && stop.code == "PressAccepted", "a StopLive is accepted with both tables full");
        const auto start = press("StartLive", IdOf(300'001U), "idle");
        Check(!start.success && start.code == "PressIdTableFull", "a StartLive is refused with the control table full");
        const auto step = Judge("live", ledger,
                                   Req("\"r-1\"", "\"press\"",
                                       StepPayload("\"StepPosition\"", "\"CAM-B\"", "\"left\"", "\"fine\"", "0")),
                                   kAliases);
        Check(!step.success && step.code == "PressIdTableFull", "a StepPosition is refused with the step table full");
    }
}

// ---------------------------------------------------------------------------
// WpdAgentV2JudgePress: the order of the checks after the form of the request
// ---------------------------------------------------------------------------

std::string ControlPayloadOf(const char* press, const std::string& id) {
    return std::string("{\"press\":\"") + press + "\",\"pressId\":\"" + id + "\"}";
}

std::string StepPayloadOf(const std::string& id, const char* alias) {
    return std::string("{\"press\":\"StepPosition\",\"pressId\":\"") + id + "\",\"cameraAlias\":\"" + alias +
           "\",\"direction\":\"left\",\"size\":\"fine\",\"seenSerial\":0}";
}

WpdAgentV2Request PressRequestOf(const std::string& payload) {
    const WpdAgentV2RequestParse parsed =
        ParseWpdAgentV2Request(Req("\"r-1\"", "\"press\"", payload), kAliases);
    Check(parsed.ok, "the press request used by the judgement tests is read");
    return parsed.request;
}

void TestJudgePress() {
    using Outcome = WpdAgentV2PressLedger::Outcome;
    using R = WpdAgentV2Rejection;
    int asked = 0;
    const auto allowed = [&asked]() {
        ++asked;
        return true;
    };
    const auto not_allowed = [&asked]() {
        ++asked;
        return false;
    };

    // Accepted: the id is remembered, and the session's rule is asked once.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        const auto judgment = WpdAgentV2JudgePress(
            PressRequestOf(ControlPayloadOf("StartLive", IdOf(1))), ledger, kAliases, allowed);
        Check(!judgment.rejection.has_value(), "an allowed press is accepted");
        Check(judgment.ledger_outcome == Outcome::Fresh && judgment.IdRemembered(), "an accepted id is remembered");
        Check(asked == 1 && ledger.ControlSize() == 1U, "the session's rule is asked once");
    }
    // The session's rule is the last check: its refusal is PressNotAllowed, and the id stays remembered.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        const WpdAgentV2Request request = PressRequestOf(ControlPayloadOf("StartLive", IdOf(1)));
        const auto first = WpdAgentV2JudgePress(request, ledger, kAliases, not_allowed);
        Check(first.rejection == R::PressNotAllowed && asked == 1, "a press the session does not allow is refused");
        Check(first.IdRemembered(), "the id of a refused press stays remembered");
        asked = 0;
        const auto second = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
        Check(second.rejection == R::PressAlreadySeen && asked == 0,
              "the same id is refused by the ledger before the session's rule is asked");
        Check(second.ledger_outcome == Outcome::AlreadySeen && !second.IdRemembered(), "a seen id is not remembered again");
    }
    // The reference camera is judged after the ledger and before the session's rule.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        const WpdAgentV2Request request = PressRequestOf(StepPayloadOf(IdOf(2), "CAM-A"));
        const auto judgment = WpdAgentV2JudgePress(request, ledger, kAliases, not_allowed);
        Check(judgment.rejection == R::CameraNotMovable && asked == 0,
              "the reference camera is refused before the session's rule is asked");
        Check(judgment.IdRemembered() && ledger.StepSize() == 1U, "the id of the refused step is remembered");
        const auto again = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
        Check(again.rejection == R::PressAlreadySeen, "the ledger comes before the reference camera");
        const auto movable = WpdAgentV2JudgePress(
            PressRequestOf(StepPayloadOf(IdOf(3), "CAM-B")), ledger, kAliases, allowed);
        Check(!movable.rejection.has_value(), "a camera that is not the reference is judged by the session's rule");
    }
    // An id that is not an id: refused by the ledger, nothing remembered, the session's rule not asked.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        WpdAgentV2Request request = PressRequestOf(ControlPayloadOf("StopLive", IdOf(4)));
        request.press_id = "not an id";
        const auto judgment = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
        Check(judgment.rejection == R::InvalidPressId && asked == 0 && ledger.ControlSize() == 0U,
              "an id that is not an id is refused and not remembered");
    }
    // Only a press is judged here.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        WpdAgentV2Request request = PressRequestOf(ControlPayloadOf("StopLive", IdOf(5)));
        for (const WpdAgentV2Operation operation :
             {WpdAgentV2Operation::Hello, WpdAgentV2Operation::State, WpdAgentV2Operation::Frame,
              WpdAgentV2Operation::CompositeFrame}) {
            request.operation = operation;
            const auto judgment = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
            Check(judgment.rejection == R::AgentFailure && asked == 0 && !judgment.IdRemembered(),
                  "an operation that is not a press is not judged as one");
        }
        Check(ledger.ControlSize() == 0U && ledger.StepSize() == 0U, "nothing is remembered for them");
    }
    // A hand step names a camera of the list: with an empty list, or a list that lacks the camera, it is refused as an
    // unknown camera before the ledger, nothing is remembered, and the session's rule is not asked.
    {
        WpdAgentV2PressLedger ledger;
        asked = 0;
        const WpdAgentV2Request request = PressRequestOf(StepPayloadOf(IdOf(30), "CAM-B"));
        for (const std::vector<std::string>& list : {std::vector<std::string>{}, std::vector<std::string>{"CAM-A"}}) {
            const auto judgment = WpdAgentV2JudgePress(request, ledger, list, allowed);
            Check(judgment.rejection == R::UnknownCameraAlias && asked == 0 && !judgment.IdRemembered(),
                  "a hand step for a camera that the list lacks is refused as unknown");
            Check(ledger.ControlSize() == 0U && ledger.StepSize() == 0U, "nothing is remembered for it");
        }
        const auto good = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
        Check(!good.rejection.has_value() && good.IdRemembered(), "the same id is new when the list is the right one");
        // The reference camera is still refused when it is on the list (the first alias).
        const auto reference = WpdAgentV2JudgePress(PressRequestOf(StepPayloadOf(IdOf(31), "CAM-A")), ledger, kAliases, allowed);
        Check(reference.rejection == R::CameraNotMovable, "the reference camera is refused");
    }
    // The session's rule throws: the press is refused, the id stays remembered, the same id is seen the second time.
    {
        WpdAgentV2PressLedger ledger;
        const auto throwing = []() -> bool { throw std::runtime_error("the session could not say"); };
        const WpdAgentV2Request request = PressRequestOf(ControlPayloadOf("StopLive", IdOf(32)));
        const auto first = WpdAgentV2JudgePress(request, ledger, kAliases, throwing);
        Check(first.rejection == R::AgentFailure && first.IdRemembered(), "a rule that throws refuses the press and keeps the id");
        const auto second = WpdAgentV2JudgePress(request, ledger, kAliases, allowed);
        Check(second.rejection == R::PressAlreadySeen, "the id of a press whose rule threw is seen the second time");
    }

    // The tables full: a StartLive and a StepPosition are refused by the ledger (the session's rule is not asked); a StopLive is
    // judged and accepted without being remembered, and the judgement says so.
    {
        WpdAgentV2PressLedger ledger;
        for (std::size_t index = 0; index < kWpdAgentV2ControlLedgerCapacity; ++index) {
            (void)ledger.Remember(WpdAgentV2Press::StartLive, IdOf(1'000U + index));
        }
        asked = 0;
        const auto start = WpdAgentV2JudgePress(
            PressRequestOf(ControlPayloadOf("StartLive", IdOf(9'000U))), ledger, kAliases, allowed);
        Check(start.rejection == R::PressIdTableFull && asked == 0 && !start.IdRemembered(),
              "a StartLive is refused with the control table full");
        const auto stop = WpdAgentV2JudgePress(
            PressRequestOf(ControlPayloadOf("StopLive", IdOf(9'001U))), ledger, kAliases, allowed);
        Check(!stop.rejection.has_value() && asked == 1, "a StopLive is judged by the session's rule with the control table full");
        Check(stop.ledger_outcome == Outcome::FreshNotRemembered && !stop.IdRemembered(),
              "the judgement says that the id of the StopLive was not remembered");
        Check(ledger.ControlSize() == kWpdAgentV2ControlLedgerCapacity, "the control table did not grow");
        const auto stop_refused = WpdAgentV2JudgePress(
            PressRequestOf(ControlPayloadOf("StopLive", IdOf(9'002U))), ledger, kAliases, not_allowed);
        Check(stop_refused.rejection == R::PressNotAllowed && stop_refused.ledger_outcome == Outcome::FreshNotRemembered,
              "a StopLive that the session does not allow is refused for that, with the control table full");
        const auto step = WpdAgentV2JudgePress(
            PressRequestOf(StepPayloadOf(IdOf(9'003U), "CAM-B")), ledger, kAliases, allowed);
        Check(!step.rejection.has_value() && step.IdRemembered(),
              "the table of the hand steps is not touched by a full control table");
    }
    {
        WpdAgentV2PressLedger ledger;
        for (std::size_t index = 0; index < kWpdAgentV2StepLedgerCapacity; ++index) {
            (void)ledger.Remember(WpdAgentV2Press::StepPosition, IdOf(1'000U + index));
        }
        asked = 0;
        const auto step = WpdAgentV2JudgePress(
            PressRequestOf(StepPayloadOf(IdOf(900'000U), "CAM-B")), ledger, kAliases, allowed);
        Check(step.rejection == R::PressIdTableFull && asked == 0, "a StepPosition is refused with the step table full");
        const auto start = WpdAgentV2JudgePress(
            PressRequestOf(ControlPayloadOf("StartLive", IdOf(900'001U))), ledger, kAliases, allowed);
        Check(!start.rejection.has_value(), "a full step table leaves the control presses alone");
    }
}

// ---------------------------------------------------------------------------
// The words for where a camera is, and a hello that has none
// ---------------------------------------------------------------------------

void TestPositionWords(const Fixtures& fixtures) {
    const std::vector<std::string>& aliases = fixtures.aliases;
    const std::vector<std::string> left_to_right{"CAM-A", "CAM-B"};
    const std::vector<std::string> swapped{"CAM-B", "CAM-A"};
    using Kind = WpdAgentV2PositionWordKind;

    // The words of every state sample are what the one function makes: the level rows and the movable cameras.
    // Before a condition is read (source none) they say the place in the registered order.
    std::size_t states = 0;
    for (const FixtureCase& item : fixtures.cases) {
        if (item.operation != "state") continue;
        const std::string text = ReadFixture(fixtures, item.response_file);
        const WpdAgentV2ResponseExpectation expectation =
            WpdAgentV2ResponseExpectation::ForState(StringOf(ParseJson(text), "requestId"), aliases);
        const WpdAgentV2ResponseParse read = ParseWpdAgentV2Response(text, expectation);
        CheckNamed(read.ok, item.id, "the state sample is read for its words");
        const auto* state = read.ok ? std::get_if<WpdAgentV2StatePayload>(&read.response.payload) : nullptr;
        if (state == nullptr) continue;
        ++states;
        const std::vector<std::string>* order =
            state->placement.source == WpdAgentV2PlacementSource::None ? nullptr : &left_to_right;
        for (const auto& entry : state->level) {
            CheckNamed(entry.position == WpdAgentV2PositionWord(entry.alias, aliases, order, Kind::Camera), item.id,
                       "a level position is the word of the function");
        }
        for (const auto& camera : state->step_cameras) {
            CheckNamed(camera.text == WpdAgentV2PositionWord(camera.alias, aliases, order, Kind::Video), item.id,
                       "a movable camera word is the word of the function");
        }
    }
    Check(states >= 7U, "the state samples were read for their words");

    // The same condition gives the same side to the camera row and to the video of the same camera.
    for (const std::string& alias : aliases) {
        for (const auto* order : {&left_to_right, &swapped}) {
            const std::string camera = WpdAgentV2PositionWord(alias, aliases, order, Kind::Camera);
            const std::string video = WpdAgentV2PositionWord(alias, aliases, order, Kind::Video);
            CheckNamed(camera.substr(0, camera.find("\xE3\x81\xAE")) == video.substr(0, video.find("\xE3\x81\xAE")),
                       alias, "the camera word and the video word name the same place");
            CheckNamed(IsWpdAgentV2NonEmptyText(camera) && IsWpdAgentV2NonEmptyText(video), alias,
                       "the words follow the text rules and name no alias");
        }
    }
    // Another condition moves the sides; a condition that does not name the two cameras says nothing about sides.
    Check(WpdAgentV2PositionWord("CAM-A", aliases, &left_to_right, Kind::Camera) !=
              WpdAgentV2PositionWord("CAM-A", aliases, &swapped, Kind::Camera),
          "the words follow the condition");
    const std::vector<std::string> not_the_cameras{"CAM-A", "CAM-C"};
    Check(WpdAgentV2PositionWord("CAM-B", aliases, &not_the_cameras, Kind::Video) ==
              WpdAgentV2PositionWord("CAM-B", aliases, nullptr, Kind::Video),
          "a condition that does not name the cameras gives the words of the registered order");
    const std::vector<std::string> three{"CAM-A", "CAM-B", "CAM-C"};
    Check(WpdAgentV2PositionWord("CAM-C", three, &three, Kind::Camera) ==
              WpdAgentV2PositionWord("CAM-C", three, nullptr, Kind::Camera),
          "three cameras are named by their place in the registered order");
    Check(WpdAgentV2PositionWord("CAM-Z", aliases, nullptr, Kind::Camera).empty(), "an alias that is not registered has no word");

    // The hello is made from the registered aliases and the amount sentences only. It is the sample byte for byte, and
    // building the words of a state under one condition and then another does not change it.
    const FixtureCase* hello_case = CaseById(fixtures, "hello");
    Check(hello_case != nullptr, "the hello case is in the index");
    if (hello_case == nullptr) return;
    const std::string hello_text = ReadFixture(fixtures, hello_case->response_file);
    const WpdAgentV2ResponseExpectation hello_expectation =
        WpdAgentV2ResponseExpectation::ForFirstHello(StringOf(ParseJson(hello_text), "requestId"));
    const WpdAgentV2ResponseParse hello_read = ParseWpdAgentV2Response(hello_text, hello_expectation);
    const auto* sample_hello = hello_read.ok ? std::get_if<WpdAgentV2HelloPayload>(&hello_read.response.payload) : nullptr;
    Check(sample_hello != nullptr, "the hello sample is read");
    if (sample_hello == nullptr) return;
    const auto build_hello = [&]() {
        return BuildWpdAgentV2HelloResponse(
            hello_expectation.request_id, MakeWpdAgentV2Hello(aliases, sample_hello->sizes));
    };
    const std::string before = build_hello();
    CheckNamed(before == Compact(hello_text), "hello", "the hello made from the registry is the sample byte for byte");
    for (const auto* order : {&left_to_right, &swapped}) {
        WpdAgentV2StatePayload state;
        for (const std::string& alias : aliases) {
            state.level.push_back({alias, WpdAgentV2PositionWord(alias, aliases, order, Kind::Camera),
                                   WpdAgentV2LevelMark::None, "no value"});
        }
        CheckNamed(!state.level[0].position.empty() && !state.level[1].position.empty(), "words",
                   "the words of a condition are made");
        CheckNamed(build_hello() == before, "hello", "the hello does not change after the words of a condition are made");
    }
}

// ---------------------------------------------------------------------------
// Text rules in every text field
// ---------------------------------------------------------------------------

const std::vector<std::string>& TextSamples() {
    static const std::vector<std::string> samples{
        "C:\\Users\\a\\b", "see D:/data", "\\\\server\\share", "\\\\?\\usb#vid_04b0&pid_0426#x",
        "usb#vid_04b0", "/Users/name/file", "/home/name", "Serial 12345", "DESKTOP-ABC",
        std::string(64, 'a'), std::string(32, '0'), "id " + std::string(32, 'F'),
        "01234567-89ab-cdef-0123-456789abcdef", "at 2001-02-03", "on 2001/02/03", "at 12:30",
        "in 2001\xE5\xB9\xB4", "a\\b", "see //host/share", "line\nbreak", "tab\there",
        std::string(513, 'x'), "\xC3\x28",
    };
    return samples;
}

WpdAgentV2StatePayload GoodState() {
    WpdAgentV2StatePayload state;
    WpdAgentCameraStatus a;
    a.alias = "CAM-A";
    a.state = WpdAgentCameraState::Live;
    a.frame_count = 3;
    a.frame_age_ms = 40;
    WpdAgentCameraStatus b = a;
    b.alias = "CAM-B";
    state.cameras = {a, b};
    state.presses = {{WpdAgentV2Press::StartLive, false, "running"},
                     {WpdAgentV2Press::StopLive, true, ""},
                     {WpdAgentV2Press::StepPosition, true, ""}};
    state.composite.status = WpdAgentV2CompositeStatus::Drawn;
    state.composite.frame_number = 5;
    state.composite.rows = {{"unconfirmed", "unconfirmed composite"}, {"position", "position text"}};
    state.placement = {WpdAgentV2PlacementSource::Manual, 2};
    state.level = {{"CAM-A", "the camera on the left", WpdAgentV2LevelMark::None, "no value"},
                   {"CAM-B", "the camera on the right", WpdAgentV2LevelMark::Collecting, "collecting"}};
    state.step_cameras = {{"CAM-B", "the video on the right"}};
    return state;
}

WpdAgentV2HelloPayload GoodHello() {
    WpdAgentV2HelloPayload hello;
    hello.cameras = kAliases;
    hello.movable_cameras = {"CAM-B"};
    hello.sizes = {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}};
    return hello;
}

template <typename Callable>
bool Throws(Callable&& callable) {
    try {
        callable();
    } catch (const WpdAgentBuildError&) {
        return true;
    }
    return false;
}

std::vector<std::uint8_t> FakeJpeg(std::size_t size) {
    std::vector<std::uint8_t> bytes(size, 0x11);
    bytes[0] = 0xFF;
    bytes[1] = 0xD8;
    bytes[size - 2] = 0xFF;
    bytes[size - 1] = 0xD9;
    return bytes;
}

void TestBuilders() {
    // The state and hello that are good.
    {
        const std::string good = BuildWpdAgentV2StateResponse("r-1", GoodState(), kAliases);
        const WpdAgentV2ResponseParse read = ParseWpdAgentV2Response(good, ExpectationOf(WpdAgentV2Operation::State));
        Check(read.ok, "a good state is written and read");
        const WpdAgentV2ResponseExpectation expectation = ExpectationOf(WpdAgentV2Operation::State);
        Check(ParseWpdAgentV2Response(good, expectation).ok, "a good state meets the expectation");
        const std::string hello = BuildWpdAgentV2HelloResponse("r-1", GoodHello());
        Check(ParseWpdAgentV2Response(hello, ExpectationOf(WpdAgentV2Operation::Hello)).ok, "a good hello is written and read");
        // The expectation is never left out: no operation or request id of the answer is checked against nothing.
        Check(!ParseWpdAgentV2Response(good, ExpectationOf(WpdAgentV2Operation::State, "")).ok,
              "an expectation without a request id is refused");
        Check(!ParseWpdAgentV2Response(good, ExpectationOf(WpdAgentV2Operation::State, "bad id")).ok,
              "an expectation with a request id of the wrong shape is refused");
        Check(!ParseWpdAgentV2Response(good, ExpectationOf(WpdAgentV2Operation::Hello)).ok,
              "a state answer to a hello request is refused");
        Check(!ParseWpdAgentV2Response(good, ExpectationOf(WpdAgentV2Operation::State, "r-2")).ok,
              "an answer with the id of another request is refused");
        WpdAgentV2ResponseExpectation no_cameras = ExpectationOf(WpdAgentV2Operation::State);
        no_cameras.registered_aliases.clear();
        Check(!ParseWpdAgentV2Response(good, no_cameras).ok,
              "a state is not read against an empty list of cameras");

    }

    // Texts: every text field refuses every text that discloses or is malformed, in the builder and
    // in the reader.
    for (const std::string& text : TextSamples()) {
        const auto build_with = [&](const std::function<void(WpdAgentV2StatePayload&)>& edit) {
            WpdAgentV2StatePayload state = GoodState();
            edit(state);
            return Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); });
        };
        CheckNamed(build_with([&](auto& s) { s.composite.rows[1].text = text; }), "row text", text);
        CheckNamed(build_with([&](auto& s) { s.level[0].text = text; }), "level text", text);
        CheckNamed(build_with([&](auto& s) { s.level[0].position = text; }), "level position", text);
        CheckNamed(build_with([&](auto& s) { s.step_cameras[0].text = text; }), "movable camera position word", text);
        CheckNamed(build_with([&](auto& s) { s.presses[0].reason = text; }), "reason", text);
        CheckNamed(build_with([&](auto& s) {
                       s.cameras[0].state = WpdAgentCameraState::Failed;
                       s.cameras[0].failure_text = text;
                   }),
                   "failure text", text);
        WpdAgentV2HelloPayload hello = GoodHello();
        hello.sizes[1].text = text;
        CheckNamed(Throws([&] { (void)BuildWpdAgentV2HelloResponse("r-1", hello); }), "amount text", text);

        // The reader: the same fields of a good document, with the text put in.
        const std::string good = BuildWpdAgentV2StateResponse("r-1", GoodState(), kAliases);
        const auto reader_refuses = [&](std::initializer_list<std::string_view> path) {
            JsonValue root = ParseJson(good);
            JsonValue* node = Find(root, path);
            if (node == nullptr) return false;
            *node = Str(text);
            return !ParseWpdAgentV2Response(Serialize(root), ExpectationOf(WpdAgentV2Operation::State)).ok;
        };
        CheckNamed(reader_refuses({"payload", "composite", "rows", "1", "text"}), "reader row text", text);
        CheckNamed(reader_refuses({"payload", "level", "0", "text"}), "reader level text", text);
        CheckNamed(reader_refuses({"payload", "level", "0", "position"}), "reader level position", text);
        CheckNamed(reader_refuses({"payload", "stepPosition", "cameras", "0", "text"}), "reader movable camera position word", text);
        CheckNamed(reader_refuses({"payload", "presses", "0", "reason"}), "reader reason", text);
        const std::string hello_text = BuildWpdAgentV2HelloResponse("r-1", GoodHello());
        JsonValue hello_root = ParseJson(hello_text);
        *Find(hello_root, {"payload", "stepPosition", "sizes", "1", "text"}) = Str(text);
        CheckNamed(!ParseWpdAgentV2Response(Serialize(hello_root), ExpectationOf(WpdAgentV2Operation::Hello)).ok,
                   "reader amount text", text);
    }
    // The sentences of the composite display do not name a camera alias, in any case. The failure text of a
    // camera (shown with the camera's own tab) may.
    for (const char* text : {"CAM-A is stopped", "stopped: cam-b", "Cam-C", "xCAM-D", "the video CAM-Z"}) {
        const auto build_with = [&](const std::function<void(WpdAgentV2StatePayload&)>& edit) {
            WpdAgentV2StatePayload state = GoodState();
            edit(state);
            return Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); });
        };
        CheckNamed(build_with([&](auto& s) { s.composite.rows[1].text = text; }), "row text names an alias", text);
        CheckNamed(build_with([&](auto& s) { s.level[0].text = text; }), "level text names an alias", text);
        CheckNamed(build_with([&](auto& s) { s.level[0].position = text; }), "level position names an alias", text);
        CheckNamed(build_with([&](auto& s) { s.step_cameras[0].text = text; }), "movable camera position word names an alias", text);
        CheckNamed(build_with([&](auto& s) { s.presses[0].reason = text; }), "reason names an alias", text);
        WpdAgentV2HelloPayload hello = GoodHello();
        hello.sizes[0].text = text;
        CheckNamed(Throws([&] { (void)BuildWpdAgentV2HelloResponse("r-1", hello); }), "amount text names an alias", text);
        const std::string good = BuildWpdAgentV2StateResponse("r-1", GoodState(), kAliases);
        JsonValue root = ParseJson(good);
        *Find(root, {"payload", "composite", "rows", "1", "text"}) = Str(text);
        CheckNamed(!ParseWpdAgentV2Response(Serialize(root), ExpectationOf(WpdAgentV2Operation::State)).ok,
                   "reader: row text names an alias", text);
        JsonValue step_root = ParseJson(good);
        *Find(step_root, {"payload", "stepPosition", "cameras", "0", "text"}) = Str(text);
        CheckNamed(!ParseWpdAgentV2Response(Serialize(step_root), ExpectationOf(WpdAgentV2Operation::State)).ok,
                   "reader: position word names an alias", text);
    }
    {
        WpdAgentV2StatePayload state = GoodState();
        state.cameras[0].state = WpdAgentCameraState::Failed;
        state.cameras[0].failure_text = "CAM-A could not be read";
        Check(!Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }),
              "the failure text of a camera may name its alias (it is shown with the camera's tab)");
        Check(!WpdAgentV2TextMentionsCameraAlias("CAM") && !WpdAgentV2TextMentionsCameraAlias("CAM-") &&
                  !WpdAgentV2TextMentionsCameraAlias("CAM-1") && !WpdAgentV2TextMentionsCameraAlias("camera A"),
              "the alias form is CAM- and a letter");
    }
    {
        // The longest allowed text is 512 bytes.
        WpdAgentV2StatePayload state = GoodState();
        state.composite.rows[1].text = std::string(512, 'x');
        Check(!Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }), "a 512 byte row text is written");
        state.composite.rows[1].text = std::string(513, 'x');
        Check(Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }), "a 513 byte row text is not");
        state = GoodState();
        state.level[0].position = std::string(512, 'x');
        Check(!Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }), "a 512 byte level position is written");
        state.level[0].position = std::string(513, 'x');
        Check(Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }), "a 513 byte level position is not");
    }

    // Rules of the state that the builder holds.
    const auto state_refused = [](const std::function<void(WpdAgentV2StatePayload&)>& edit,
                                  std::string_view name) {
        WpdAgentV2StatePayload state = GoodState();
        edit(state);
        CheckNamed(Throws([&] { (void)BuildWpdAgentV2StateResponse("r-1", state, kAliases); }), "state rule", name);
        CheckNamed(CheckWpdAgentV2State(state, &kAliases) != nullptr, "state rule check", name);
    };
    state_refused([](auto& s) { s.cameras.pop_back(); s.level.pop_back(); }, "the cameras differ from hello");
    state_refused([](auto& s) { std::swap(s.cameras[0], s.cameras[1]); }, "the cameras are in another order");
    state_refused([](auto& s) { s.presses.pop_back(); }, "two presses");
    state_refused([](auto& s) { std::swap(s.presses[1], s.presses[2]); }, "the presses are in another order");
    state_refused([](auto& s) { s.presses[0].reason.clear(); }, "not allowed without a reason");
    state_refused([](auto& s) { s.presses[1].reason = "x"; }, "allowed with a reason");
    state_refused([](auto& s) { s.composite.unconfirmed = false; }, "the unconfirmed mark is off");
    state_refused([](auto& s) { s.composite.status = WpdAgentV2CompositeStatus::Unavailable; }, "frame number with status unavailable");
    state_refused([](auto& s) { s.composite.frame_number = 0; }, "status drawn without a frame number");
    state_refused([](auto& s) { s.composite.status = WpdAgentV2CompositeStatus::NotBuilt; s.composite.frame_number = 0; }, "status notBuilt without a frame number");
    state_refused([](auto& s) { s.composite.rows.clear(); }, "no rows");
    state_refused([](auto& s) { s.composite.rows.resize(17, {"kindx", "text"}); }, "17 rows");
    state_refused([](auto& s) { std::swap(s.composite.rows[0], s.composite.rows[1]); }, "the first row is not unconfirmed");
    state_refused([](auto& s) { s.composite.rows[1].kind = "unconfirmed"; }, "a kind twice");
    state_refused([](auto& s) { s.composite.rows[1].kind.clear(); }, "an empty kind");
    state_refused([](auto& s) { s.composite.rows[1].kind = std::string(33, 'a'); }, "a 33 character kind");
    state_refused([](auto& s) { s.composite.rows[1].kind = "seam-still"; }, "a kind with a dash");
    state_refused([](auto& s) { s.composite.rows[1].kind = "seam1"; }, "a kind with a digit");
    state_refused([](auto& s) { s.composite.rows[1].text.clear(); }, "an empty row text");
    state_refused([](auto& s) { s.placement = {WpdAgentV2PlacementSource::None, 1}; }, "source none with a serial");
    state_refused([](auto& s) { s.level.pop_back(); }, "fewer level entries than cameras");
    state_refused([](auto& s) { s.level[0].alias = "CAM-B"; }, "the level entries are not in the order of the cameras");
    state_refused([](auto& s) { s.level[0].text.clear(); }, "an empty level text");
    state_refused([](auto& s) { s.level[0].position.clear(); }, "an empty level position");
    state_refused([](auto& s) { s.step_cameras[0].text.clear(); }, "an empty movable camera position word");
    state_refused([](auto& s) { s.step_cameras.clear(); }, "no movable cameras for two cameras");
    state_refused([](auto& s) { s.step_cameras[0].alias = "CAM-A"; }, "the movable camera is the reference camera");
    state_refused([](auto& s) { s.cameras[0].frame_age_ms.reset(); }, "frame age null with frames");
    state_refused([](auto& s) { s.cameras[0].failure_text = "x"; }, "failure text on a live camera");
    {
        // 16 rows are the limit.
        WpdAgentV2StatePayload state = GoodState();
        state.composite.rows = {{"unconfirmed", "text"}};
        for (std::size_t index = 1; index < kWpdAgentV2MaxCompositeRows; ++index) {
            state.composite.rows.push_back({std::string(1, static_cast<char>('a' + index)), "text"});
        }
        Check(CheckWpdAgentV2State(state, &kAliases) == nullptr, "16 rows are allowed");
        // A kind that is not known to this reader is shown as it is: the set is open.
        state.composite.rows[1].kind = "somethingNew";
        Check(CheckWpdAgentV2State(state, &kAliases) == nullptr, "an unknown row kind is allowed (the set is open)");
        state.placement = {WpdAgentV2PlacementSource::FixedCondition, 0};
        Check(CheckWpdAgentV2State(state, &kAliases) == nullptr, "source fixed-condition with serial 0 is allowed");
    }
    // Hello rules.
    const auto hello_refused = [](const std::function<void(WpdAgentV2HelloPayload&)>& edit, std::string_view name) {
        WpdAgentV2HelloPayload hello = GoodHello();
        edit(hello);
        CheckNamed(Throws([&] { (void)BuildWpdAgentV2HelloResponse("r-1", hello); }), "hello rule", name);
    };
    hello_refused([](auto& h) { h.stage = 1; }, "stage 1");
    hello_refused([](auto& h) { h.cameras.clear(); h.movable_cameras.clear(); }, "no cameras");
    hello_refused([](auto& h) { h.cameras = {"CAM-A", "CAM-A"}; }, "a repeated alias");
    hello_refused([](auto& h) { h.movable_cameras = {"CAM-A"}; }, "the movable camera is the reference camera");
    hello_refused([](auto& h) { h.movable_cameras.clear(); }, "no movable cameras for two cameras");
    hello_refused([](auto& h) { h.movable_cameras = {"CAM-B", "CAM-C"}; }, "movable cameras that are not cameras");
    hello_refused([](auto& h) { h.sizes.pop_back(); }, "the smallest size missing");
    hello_refused([](auto& h) { h.sizes.erase(h.sizes.begin() + 1, h.sizes.end()); }, "one size");
    hello_refused([](auto& h) { h.sizes.push_back(h.sizes.back()); }, "a size too many");
    hello_refused([](auto& h) { std::swap(h.sizes[0], h.sizes[1]); }, "sizes in another order");
    hello_refused([](auto& h) { std::swap(h.sizes[1], h.sizes[2]); }, "the smallest size before the coarse one");
    hello_refused([](auto& h) { h.sizes[0].text.clear(); }, "an empty amount text");
    {
        // A one camera rig has no movable camera; that is not a violation.
        WpdAgentV2HelloPayload hello = GoodHello();
        hello.cameras = {"CAM-A"};
        hello.movable_cameras.clear();
        Check(!Throws([&] { (void)BuildWpdAgentV2HelloResponse("r-1", hello); }), "a one camera hello is written");
        // 8 cameras are the limit.
        hello.cameras = {"CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H"};
        hello.movable_cameras.clear();
        for (std::size_t index = 1; index < hello.cameras.size(); ++index) {
            hello.movable_cameras.push_back(hello.cameras[index]);
        }
        Check(!Throws([&] { (void)BuildWpdAgentV2HelloResponse("r-1", hello); }), "an 8 camera hello is written");
    }

    // Press answers.
    {
        WpdAgentV2PressPayload press;
        press.press = WpdAgentV2Press::StartLive;
        press.press_id = kPressId;
        const std::string start = BuildWpdAgentV2PressResponse("r-1", press);
        Check(start == "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"simulation\":false,\"marker\":\"WpdDual\","
                       "\"requestId\":\"r-1\",\"success\":true,\"resultCode\":\"PressAccepted\",\"payload\":"
                       "{\"press\":\"StartLive\",\"pressId\":\"" + kPressId + "\"}}",
              "StartLive answer text");
        press.press = WpdAgentV2Press::StepPosition;
        press.camera_alias = "CAM-B";
        press.direction = WpdAgentV2Direction::Down;
        press.size = WpdAgentV2StepSize::Fine;
        press.seen_serial = 9;
        const std::string step = BuildWpdAgentV2PressResponse("r-2", press);
        const WpdAgentV2ResponseExpectation expectation = WpdAgentV2ResponseExpectation::ForPress("r-2", press);
        Check(ParseWpdAgentV2Response(step, expectation).ok, "the step answer repeats the step request");
        // The press that was sent cannot be left out: the answer is not read against nothing.
        WpdAgentV2ResponseExpectation without_press = expectation;
        without_press.press.reset();
        Check(!ParseWpdAgentV2Response(step, without_press).ok, "an expectation without the press that was sent is refused");
        Check(!ParseWpdAgentV2Response(BuildWpdAgentV2PressResponse("r-2", WpdAgentV2PressPayload{WpdAgentV2Press::StopLive, kPressId}),
                                       without_press).ok,
              "an answer to a stop is not read against no press either");
        for (const auto& edit : std::vector<std::function<void(WpdAgentV2PressPayload&)>>{
                 [](auto& p) { p.camera_alias = "CAM-A"; }, [](auto& p) { p.direction = WpdAgentV2Direction::Up; },
                 [](auto& p) { p.size = WpdAgentV2StepSize::Coarse; }, [](auto& p) { p.seen_serial = 10; },
                 [](auto& p) { p.press_id = "efefefefefefefefefefefefefefefef"; },
                 [](auto& p) { p.press = WpdAgentV2Press::StopLive; }}) {
            WpdAgentV2PressPayload other = press;
            edit(other);
            WpdAgentV2ResponseExpectation changed = expectation;
            changed.press = other;
            Check(!ParseWpdAgentV2Response(step, changed).ok,
                  "a step answer that differs from the step request in one field is a violation");
        }
        WpdAgentV2PressPayload bad = press;
        bad.camera_alias = "cam-b";
        Check(Throws([&] { (void)BuildWpdAgentV2PressResponse("r-2", bad); }), "a bad alias is not written");
        bad = press;
        bad.seen_serial = kWpdAgentV2MaxCounter + 1U;
        Check(Throws([&] { (void)BuildWpdAgentV2PressResponse("r-2", bad); }), "a seen serial out of range is not written");
    }

    // Pictures.
    {
        const std::vector<std::uint8_t> jpeg = FakeJpeg(100);
        const std::string frame = BuildWpdAgentV2FrameResponse("r-1", "CAM-A", 3, 640, 424, jpeg);
        const std::vector<std::string> both{"CAM-A", "CAM-B"};
        using Expectation = WpdAgentV2ResponseExpectation;
        Check(ParseWpdAgentV2Response(frame, Expectation::ForFrame("r-1", "CAM-A", both)).ok, "a frame is written and read");
        // The camera that was asked for, and the registered cameras, cannot be left out or wrong.
        Check(!ParseWpdAgentV2Response(frame, Expectation::ForFrame("r-1", "", both)).ok,
              "a frame is not read against no camera");
        Check(!ParseWpdAgentV2Response(frame, Expectation::ForFrame("r-1", "CAM-A", {})).ok,
              "a frame is not read against no registered cameras");
        Check(!ParseWpdAgentV2Response(frame, Expectation::ForFrame("r-1", "CAM-B", both)).ok,
              "a frame from another camera than the one asked for is refused");
        Check(!ParseWpdAgentV2Response(frame, Expectation::ForFrame("r-1", "CAM-A", {"CAM-B", "CAM-C"})).ok,
              "a frame from a camera that is not registered is refused");
        Check(!ParseWpdAgentV2Response(frame, Expectation::ForRefusal("r-1")).ok,
              "an expectation of a refusal does not read a success");
        Check(!ParseWpdAgentV2Response(frame, ExpectationOf(WpdAgentV2Operation::CompositeFrame)).ok,
              "a frame answer to a composite frame request is refused");
        const std::string composite = BuildWpdAgentV2CompositeFrameResponse("r-1", 3, 0, 640, 424, jpeg);
        const WpdAgentV2ResponseParse read =
            ParseWpdAgentV2Response(composite, ExpectationOf(WpdAgentV2Operation::CompositeFrame));
        Check(read.ok, "a composite frame is written and read");
        const auto* payload = std::get_if<WpdAgentV2CompositeFramePayload>(&read.response.payload);
        Check(payload != nullptr && payload->jpeg == jpeg && payload->placement_serial == 0U &&
                  payload->frame_number == 3U && payload->width == 640U && payload->height == 424U,
              "a composite frame is read back as it was written");
        // The composite has its own limits: the same numbers as a frame, and its own constants.
        Check(!Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 1024, 1024, FakeJpeg(kWpdAgentV2MaxCompositeFrameBytes)); }),
              "a composite frame at the limits is written");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 1025, 100, jpeg); }), "1025 wide is not");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 100, 1025, jpeg); }), "1025 high is not");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 0, 100, jpeg); }), "0 wide is not");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 100, 100, FakeJpeg(kWpdAgentV2MaxCompositeFrameBytes + 1U)); }),
              "a composite frame over 256 KiB is not (it is answered with CompositeFrameTooLarge instead)");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 0, 0, 100, 100, jpeg); }), "frame number 0 is not");
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, kWpdAgentV2MaxCounter + 1U, 100, 100, jpeg); }),
              "a placement serial out of range is not");
        std::vector<std::uint8_t> broken = jpeg;
        broken[0] = 0;
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 100, 100, broken); }), "a picture without SOI is not");
        broken = jpeg;
        broken.back() = 0;
        Check(Throws([&] { (void)BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 100, 100, broken); }), "a picture without EOI is not");
        Check(Throws([&] { (void)BuildWpdAgentV2FrameResponse("r-1", "CAM-A", 0, 100, 100, jpeg); }), "a frame number 0 is not");
    }

    // Refusals: always written, with the fixed sentence, and with "rejected" for a bad id.
    for (const auto& entry : kWpdAgentV2Rejections) {
        const std::string good = BuildWpdAgentV2Rejection(entry.rejection, "r-1");
        const WpdAgentV2ResponseParse read = ParseWpdAgentV2Response(good, WpdAgentV2ResponseExpectation::ForRefusal("r-1"));
        CheckNamed(read.ok && !read.response.success && read.response.result_code == entry.code,
                   "refusal", std::string(entry.code));
        const std::string rejected = BuildWpdAgentV2Rejection(entry.rejection, "bad id");
        CheckNamed(rejected.find("\"requestId\":\"rejected\"") != std::string::npos, "refusal", "bad id becomes rejected");
        CheckNamed(!ResponseHasLeak(good), "refusal sentence has no leak", std::string(entry.code));
        CheckNamed(IsValidWpdAgentText(entry.detail, kWpdAgentMaxDetailBytes) && !entry.detail.empty(),
                   "refusal sentence is a valid text", std::string(entry.code));
    }
}

// ---------------------------------------------------------------------------
// Mutations of the responses
// ---------------------------------------------------------------------------

void TestResponseReaderRefusals(const Fixtures& fixtures) {
    const auto load = [&fixtures](const char* name) { return ParseJson(ReadFixture(fixtures, name)); };
    using Adjust = std::function<void(WpdAgentV2ResponseExpectation&)>;
    // The expectation of a mutation is the one that fits the sample before it was changed, so that a violation is
    // there because of the change. The sample itself is read without a violation unless the expectation is adjusted.
    const auto expectation_of = [&fixtures](const JsonValue& original, std::string_view name, const Adjust& adjust) {
        WpdAgentV2ResponseExpectation expectation = ExpectationOfRoot(original, fixtures.aliases);
        if (adjust) {
            adjust(expectation);
        } else {
            CheckNamed(ParseWpdAgentV2Response(Serialize(original), expectation).ok, "mutation base", name);
        }
        return expectation;
    };
    const auto violates = [](std::string_view name, const JsonValue& root,
                             const WpdAgentV2ResponseExpectation& expectation) {
        const WpdAgentV2ResponseParse read = ParseWpdAgentV2Response(Serialize(root), expectation);
        CheckNamed(!read.ok, "mutation", name);
    };
    const auto mutate = [&](const char* file, std::string_view name,
                            std::initializer_list<std::string_view> path, JsonValue replacement,
                            const Adjust& adjust = nullptr) {
        JsonValue root = load(file);
        const WpdAgentV2ResponseExpectation expectation = expectation_of(root, name, adjust);
        JsonValue* node = Find(root, path);
        CheckNamed(node != nullptr, "mutation path", name);
        if (node == nullptr) return;
        *node = std::move(replacement);
        violates(name, root, expectation);
    };
    const auto remove = [&](const char* file, std::string_view name,
                            std::initializer_list<std::string_view> parent, const char* key) {
        JsonValue root = load(file);
        const WpdAgentV2ResponseExpectation expectation = expectation_of(root, name, nullptr);
        JsonValue* node = Find(root, parent);
        CheckNamed(node != nullptr, "mutation path", name);
        if (node == nullptr) return;
        node->object.erase(key);
        violates(name, root, expectation);
    };
    const auto add = [&](const char* file, std::string_view name,
                         std::initializer_list<std::string_view> parent, const char* key) {
        JsonValue root = load(file);
        const WpdAgentV2ResponseExpectation expectation = expectation_of(root, name, nullptr);
        JsonValue* node = Find(root, parent);
        CheckNamed(node != nullptr, "mutation path", name);
        if (node == nullptr) return;
        node->object[key] = Num("1");
        violates(name, root, expectation);
    };

    // Envelope.
    mutate("hello.response.json", "schema v1", {"schemaVersion"}, Str("a0.camera-agent.wpd-dual.v1"));
    mutate("hello.response.json", "schema v3", {"schemaVersion"}, Str("a0.camera-agent.wpd-dual.v3"));
    mutate("hello.response.json", "simulation true", {"simulation"}, Bool(true));
    mutate("hello.response.json", "other marker", {"marker"}, Str("HardwareBinding"));
    mutate("hello.response.json", "result code of another operation", {"resultCode"}, Str("AgentState"));
    mutate("hello.response.json", "unknown result code", {"resultCode"}, Str("Accepted"));
    mutate("hello.response.json", "success flag as a string", {"success"}, Str("true"));
    add("hello.response.json", "envelope extra", {}, "extra");
    remove("hello.response.json", "envelope without success", {}, "success");
    {
        // The sample answers the request "wd-0001".
        mutate("hello.response.json", "request id of another request", {"requestId"}, Str("wd-9999"));
        // "rejected" is allowed only on a refusal.
        mutate("hello.response.json", "rejected on a success", {"requestId"}, Str("rejected"));
        const WpdAgentV2ResponseExpectation expectation =
            WpdAgentV2ResponseExpectation::ForState("wd-0001", fixtures.aliases);
        const WpdAgentV2ResponseParse wrong = ParseWpdAgentV2Response(
            ReadFixture(fixtures, "hello.response.json"), expectation);
        Check(!wrong.ok, "a hello answer to a state request is a violation");
    }

    // hello.
    add("hello.response.json", "hello extra", {"payload"}, "extra");
    remove("hello.response.json", "hello without stage", {"payload"}, "stage");
    remove("hello.response.json", "hello without stepPosition", {"payload"}, "stepPosition");
    mutate("hello.response.json", "stage 1", {"payload", "stage"}, Num("1"));
    mutate("hello.response.json", "stage 3", {"payload", "stage"}, Num("3"));
    mutate("hello.response.json", "stage as a string", {"payload", "stage"}, Str("2"));
    mutate("hello.response.json", "presses as in v1", {"payload", "presses"}, Arr({Str("StartLive"), Str("StopLive")}));
    mutate("hello.response.json", "presses in another order", {"payload", "presses"},
           Arr({Str("StepPosition"), Str("StartLive"), Str("StopLive")}));
    mutate("hello.response.json", "a fourth press", {"payload", "presses"},
           Arr({Str("StartLive"), Str("StopLive"), Str("StepPosition"), Str("PauseLive")}));
    mutate("hello.response.json", "movable cameras that include the reference", {"payload", "stepPosition", "cameras"},
           Arr({Str("CAM-A"), Str("CAM-B")}));
    mutate("hello.response.json", "movable cameras with a position word", {"payload", "stepPosition", "cameras"},
           Arr({Obj({{"alias", Str("CAM-B")}, {"text", Str("right side")}})}));
    mutate("hello.response.json", "a movable camera that is the reference", {"payload", "stepPosition", "cameras"},
           Arr({Str("CAM-A")}));
    mutate("hello.response.json", "a movable camera alias case", {"payload", "stepPosition", "cameras", "0"}, Str("cam-b"));
    mutate("hello.response.json", "a movable camera alias type", {"payload", "stepPosition", "cameras", "0"}, Num("1"));
    mutate("hello.response.json", "no movable cameras", {"payload", "stepPosition", "cameras"}, Arr({}));
    mutate("hello.response.json", "directions in another order", {"payload", "stepPosition", "directions"},
           Arr({Str("right"), Str("left"), Str("up"), Str("down"), Str("rotateCcw"), Str("rotateCw")}));
    mutate("hello.response.json", "five directions", {"payload", "stepPosition", "directions"},
           Arr({Str("left"), Str("right"), Str("up"), Str("down"), Str("rotateCcw")}));
    mutate("hello.response.json", "a direction case", {"payload", "stepPosition", "directions", "0"}, Str("Left"));
    mutate("hello.response.json", "size name", {"payload", "stepPosition", "sizes", "0", "size"}, Str("medium"));
    mutate("hello.response.json", "sizes in another order", {"payload", "stepPosition", "sizes", "0", "size"}, Str("coarse"));
    mutate("hello.response.json", "an empty amount text", {"payload", "stepPosition", "sizes", "0", "text"}, Str(""));
    add("hello.response.json", "step position extra", {"payload", "stepPosition"}, "extra");
    add("hello.response.json", "size entry extra", {"payload", "stepPosition", "sizes", "0"}, "extra");
    mutate("hello.response.json", "hello cameras that are not the expected list", {"payload", "stage"}, Num("2"),
           [](WpdAgentV2ResponseExpectation& expectation) { expectation.registered_aliases = {"CAM-A", "CAM-B", "CAM-C"}; });

    // state: fields.
    add("state-live.response.json", "state extra", {"payload"}, "extra");
    remove("state-live.response.json", "state without composite", {"payload"}, "composite");
    remove("state-live.response.json", "state without placement", {"payload"}, "placement");
    remove("state-live.response.json", "state without level", {"payload"}, "level");
    add("state-live.response.json", "composite extra", {"payload", "composite"}, "extra");
    remove("state-live.response.json", "composite without rows", {"payload", "composite"}, "rows");
    add("state-live.response.json", "placement extra", {"payload", "placement"}, "extra");
    remove("state-live.response.json", "placement without serial", {"payload", "placement"}, "serial");
    add("state-live.response.json", "row extra", {"payload", "composite", "rows", "0"}, "extra");
    remove("state-live.response.json", "row without kind", {"payload", "composite", "rows", "0"}, "kind");
    add("state-live.response.json", "level extra", {"payload", "level", "0"}, "extra");
    remove("state-live.response.json", "level without mark", {"payload", "level", "0"}, "mark");
    remove("state-live.response.json", "level without position", {"payload", "level", "0"}, "position");
    add("state-live.response.json", "camera extra", {"payload", "cameras", "0"}, "extra");
    add("state-live.response.json", "press extra", {"payload", "presses", "0"}, "extra");
    // The moves table of the earlier draft is not part of v2.
    add("state-live.response.json", "a moves table", {"payload", "placement"}, "moves");

    // state: values.
    mutate("state-live.response.json", "composite status", {"payload", "composite", "status"}, Str("condition"));
    mutate("state-live.response.json", "composite status case", {"payload", "composite", "status"}, Str("Drawn"));
    mutate("state-live.response.json", "unconfirmed false", {"payload", "composite", "unconfirmed"}, Bool(false));
    mutate("state-live.response.json", "unconfirmed as a string", {"payload", "composite", "unconfirmed"}, Str("true"));
    mutate("state-live.response.json", "drawn with frame number 0", {"payload", "composite", "frameNumber"}, Num("0"));
    mutate("state-live.response.json", "frame number as a string", {"payload", "composite", "frameNumber"}, Str("7"));
    mutate("state-live.response.json", "frame number out of range", {"payload", "composite", "frameNumber"}, Num("2147483648"));
    mutate("state-live.response.json", "frame number negative", {"payload", "composite", "frameNumber"}, Num("-1"));
    mutate("state-initial.response.json", "unavailable with a frame number", {"payload", "composite", "frameNumber"}, Num("1"));
    mutate("state-live.response.json", "rows empty", {"payload", "composite", "rows"}, Arr({}));
    mutate("state-live.response.json", "first row not unconfirmed", {"payload", "composite", "rows", "0", "kind"}, Str("position"));
    mutate("state-live.response.json", "a kind twice", {"payload", "composite", "rows", "1", "kind"}, Str("unconfirmed"));
    mutate("state-live.response.json", "a kind with a digit", {"payload", "composite", "rows", "1", "kind"}, Str("seam2"));
    mutate("state-live.response.json", "an empty kind", {"payload", "composite", "rows", "1", "kind"}, Str(""));
    mutate("state-live.response.json", "an empty row text", {"payload", "composite", "rows", "1", "text"}, Str(""));
    mutate("state-live.response.json", "row text type", {"payload", "composite", "rows", "1", "text"}, Num("1"));
    mutate("state-live.response.json", "placement source", {"payload", "placement", "source"}, Str("hand"));
    mutate("state-live.response.json", "placement source old name", {"payload", "placement", "source"}, Str("condition"));
    mutate("state-live.response.json", "placement serial out of range", {"payload", "placement", "serial"}, Num("2147483648"));
    mutate("state-live.response.json", "placement serial fraction", {"payload", "placement", "serial"}, Num("1.0"));
    mutate("state-live.response.json", "placement serial as a string", {"payload", "placement", "serial"}, Str("0"));
    mutate("state-initial.response.json", "source none with a serial", {"payload", "placement", "serial"}, Num("1"));
    mutate("state-live.response.json", "level mark", {"payload", "level", "0", "mark"}, Str("bodyVerified"));
    mutate("state-live.response.json", "level mark case", {"payload", "level", "0", "mark"}, Str("None"));
    mutate("state-live.response.json", "level alias", {"payload", "level", "0", "alias"}, Str("CAM-B"));
    mutate("state-live.response.json", "level entries", {"payload", "level"}, Arr({}));
    mutate("state-live.response.json", "an empty level text", {"payload", "level", "0", "text"}, Str(""));
    mutate("state-live.response.json", "an empty level position", {"payload", "level", "0", "position"}, Str(""));
    mutate("state-live.response.json", "a level position type", {"payload", "level", "0", "position"}, Num("1"));
    remove("state-live.response.json", "state without stepPosition", {"payload"}, "stepPosition");
    add("state-live.response.json", "state stepPosition extra", {"payload", "stepPosition"}, "extra");
    remove("state-live.response.json", "state stepPosition without cameras", {"payload", "stepPosition"}, "cameras");
    add("state-live.response.json", "state movable camera extra", {"payload", "stepPosition", "cameras", "0"}, "extra");
    remove("state-live.response.json", "state movable camera without text", {"payload", "stepPosition", "cameras", "0"}, "text");
    mutate("state-live.response.json", "state movable camera as an alias string", {"payload", "stepPosition", "cameras"}, Arr({Str("CAM-B")}));
    mutate("state-live.response.json", "state movable cameras that are not the cameras without the first", {"payload", "stepPosition", "cameras"},
           Arr({Obj({{"alias", Str("CAM-A")}, {"text", Str("left side")}})}));
    mutate("state-live.response.json", "state no movable cameras for two cameras", {"payload", "stepPosition", "cameras"}, Arr({}));
    mutate("state-live.response.json", "state movable camera alias case", {"payload", "stepPosition", "cameras", "0", "alias"}, Str("cam-b"));
    mutate("state-live.response.json", "state movable camera without a position word", {"payload", "stepPosition", "cameras", "0", "text"}, Str(""));
    mutate("state-live.response.json", "state movable camera position word with an alias", {"payload", "stepPosition", "cameras", "0", "text"}, Str("CAM-B"));
    mutate("state-live.response.json", "state movable camera position word type", {"payload", "stepPosition", "cameras", "0", "text"}, Num("1"));
    mutate("state-live.response.json", "press StepPosition name", {"payload", "presses", "2", "press"}, Str("StopLive"));
    mutate("state-live.response.json", "reason with allowed", {"payload", "presses", "2", "reason"}, Str("not now"));
    mutate("state-live.response.json", "camera alias", {"payload", "cameras", "0", "alias"}, Str("CAM-B"));
    mutate("state-live.response.json", "camera state", {"payload", "cameras", "0", "state"}, Str("paused"));
    mutate("state-live.response.json", "frame count fraction", {"payload", "cameras", "0", "frameCount"}, Num("1.5"));
    mutate("state-live.response.json", "frame age null with frames", {"payload", "cameras", "0", "frameAgeMs"}, Null());
    {
        // The registered aliases the expectation holds are the order of the cameras and of the level entries.
        mutate("state-live.response.json", "state in another camera order", {"payload", "placement", "serial"}, Num("0"),
               [](WpdAgentV2ResponseExpectation& expectation) { expectation.registered_aliases = {"CAM-B", "CAM-A"}; });
        // A state is not read against an empty list of cameras.
        mutate("state-live.response.json", "state read against no cameras", {"payload", "placement", "serial"}, Num("0"),
               [](WpdAgentV2ResponseExpectation& expectation) { expectation.registered_aliases.clear(); });
    }

    // Refusals: the fixed sentence only.
    mutate("refuse-step-unknown-direction.response.json", "refusal sentence repeats the direction",
           {"payload", "detail"}, Str("the direction forward is not in the direction table"));
    mutate("refuse-step-alias-case.response.json", "refusal sentence repeats the alias",
           {"payload", "detail"}, Str("the camera alias cam-b is not a registered alias"));
    mutate("refuse-step-unknown-size.response.json", "refusal sentence is another sentence",
           {"payload", "detail"}, Str("the step size is not in the direction table"));
    mutate("refuse-step-seen-serial-type.response.json", "refusal sentence repeats the serial",
           {"payload", "detail"}, Str("a field has a type that is not allowed: 2"));
    mutate("refuse-step-reference-camera.response.json", "refusal sentence is empty", {"payload", "detail"}, Str(""));
    mutate("refuse-step-reference-camera.response.json", "refusal code from another version", {"resultCode"}, Str("CameraNotMovable2"));
    mutate("refuse-step-reference-camera.response.json", "refusal detail type", {"payload", "detail"}, Num("5"));
    mutate("composite-frame-unavailable.response.json", "a reason in a refusal", {"payload", "detail"}, Str("no composite frame is available (not live)"));
    add("composite-frame-unavailable.response.json", "a reason field in a refusal", {"payload"}, "reason");
    add("refuse-step-reference-camera.response.json", "refusal extra", {"payload"}, "extra");

    // Pictures.
    {
        const char* file = "composite-frame.response.json";
        mutate(file, "composite frame number 0", {"payload", "frameNumber"}, Num("0"));
        mutate(file, "composite serial out of range", {"payload", "placementSerial"}, Num("2147483648"));
        mutate(file, "composite serial negative", {"payload", "placementSerial"}, Num("-1"));
        mutate(file, "composite width 0", {"payload", "width"}, Num("0"));
        mutate(file, "composite width 1025", {"payload", "width"}, Num("1025"));
        mutate(file, "composite height 1025", {"payload", "height"}, Num("1025"));
        mutate(file, "composite bytes 0", {"payload", "frameBytes"}, Num("0"));
        mutate(file, "composite bytes over the limit", {"payload", "frameBytes"}, Num("262145"));
        mutate(file, "composite bytes do not match", {"payload", "frameBytes"}, Num("645"));
        mutate(file, "composite data type", {"payload", "frameBase64"}, Num("5"));
        mutate(file, "composite data empty", {"payload", "frameBase64"}, Str(""));
        mutate(file, "composite data not base64", {"payload", "frameBase64"}, Str("!!!!"));
        add(file, "composite extra", {"payload"}, "extra");
        remove(file, "composite without serial", {"payload"}, "placementSerial");
        {
            // The camera alias of a frame is not a field of the composite frame.
            JsonValue root = load(file);
            root.object["payload"].object["cameraAlias"] = Str("CAM-A");
            violates("composite frame with an alias", root, ExpectationOfRoot(root, fixtures.aliases));
        }
        // SOI and EOI.
        const JsonValue sample = load(file);
        std::string base64 = sample.object.at("payload").object.at("frameBase64").string;
        auto decoded = DecodeWpdAgentBase64(base64, kWpdAgentV2MaxCompositeFrameBytes);
        Check(decoded.has_value() && decoded->size() == 644U, "the composite sample picture is 644 bytes");
        if (decoded.has_value()) {
            for (const std::size_t position : {static_cast<std::size_t>(0), static_cast<std::size_t>(1),
                                               decoded->size() - 2U, decoded->size() - 1U}) {
                std::vector<std::uint8_t> bytes = *decoded;
                bytes[position] ^= 0x01U;
                JsonValue root = sample;
                root.object["payload"].object["frameBase64"] = Str(EncodeWpdAgentBase64(bytes));
                violates("composite picture marker " + std::to_string(position), root, ExpectationOfRoot(root, fixtures.aliases));
            }
        }
        // A composite frame of exactly 256 KiB is read; one byte more is not.
        const std::vector<std::uint8_t> big = FakeJpeg(kWpdAgentV2MaxCompositeFrameBytes);
        const std::string answer = BuildWpdAgentV2CompositeFrameResponse("r-1", 1, 0, 1024, 1024, big);
        const WpdAgentV2ResponseParse read =
            ParseWpdAgentV2Response(answer, ExpectationOf(WpdAgentV2Operation::CompositeFrame));
        Check(read.ok, "a composite frame of 256 KiB is read");
        Check(answer.size() <= kWpdAgentMaxResponseBytes, "a composite frame of 256 KiB is within the response limit");
        // A frame keeps its own (equal) limits and its own alias.
        mutate("frame.response.json", "frame alias", {"payload", "cameraAlias"}, Str("cam-a"));
        mutate("frame.response.json", "frame width", {"payload", "width"}, Num("1025"));
        {
            JsonValue root = load("frame.response.json");
            root.object["payload"].object["placementSerial"] = Num("1");
            violates("frame with a placement serial", root, ExpectationOfRoot(root, fixtures.aliases));
        }
        mutate("frame.response.json", "frame from another camera", {"payload", "width"}, Num("32"),
               [](WpdAgentV2ResponseExpectation& expectation) { expectation.camera_alias = "CAM-B"; });
    }

    // Press answers.
    mutate("press-step.response.json", "press answer without the step fields", {"payload", "press"}, Str("StartLive"));
    remove("press-step.response.json", "press answer without seenSerial", {"payload"}, "seenSerial");
    add("press-step.response.json", "press answer extra", {"payload"}, "extra");
    mutate("press-step.response.json", "press answer direction", {"payload", "direction"}, Str("forward"));
    mutate("press-step.response.json", "press answer size", {"payload", "size"}, Str("big"));
    mutate("press-step.response.json", "press answer alias", {"payload", "cameraAlias"}, Str("cam-b"));
    mutate("press-step.response.json", "press answer seenSerial type", {"payload", "seenSerial"}, Str("0"));
    mutate("press-step.response.json", "press answer seenSerial range", {"payload", "seenSerial"}, Num("2147483648"));
    mutate("press-step.response.json", "press answer id", {"payload", "pressId"}, Str("ABAB"));
    add("press-start.response.json", "StartLive answer with a step field", {"payload"}, "direction");
}

// ---------------------------------------------------------------------------
// Names, tables and constants
// ---------------------------------------------------------------------------

void TestNamesAndConstants() {
    Check(kWpdAgentV2SchemaVersion == "a0.camera-agent.wpd-dual.v2", "schema version name");
    Check(kWpdAgentSchemaVersion == "a0.camera-agent.wpd-dual.v1", "the v1 schema version is not changed");
    Check(kWpdAgentStage == 1U && kWpdAgentV2Stage == 2U, "stages");
    Check(kWpdAgentV2MaxCompositeFrameBytes == 262'144U, "composite frame byte limit");
    Check(kWpdAgentV2MaxCompositeFrameDimension == 1024U, "composite frame dimension limit");
    Check(kWpdAgentV2MaxCompositeRows == 16U, "row limit");
    Check(kWpdAgentV2ControlLedgerCapacity == 1024U && kWpdAgentV2StepLedgerCapacity == 65'536U, "ledger capacities");

    // The refusal table: the first 16 codes are the v1 codes in the v1 order with the v1 sentences (the
    // protocol identity sentence names the version), the next 5 are the v2 codes.
    Check(kWpdAgentV2Rejections.size() == 21U && kWpdAgentRejections.size() == 16U, "refusal table sizes");
    std::set<std::string> codes;
    for (std::size_t index = 0; index < kWpdAgentV2Rejections.size(); ++index) {
        const auto& entry = kWpdAgentV2Rejections[index];
        Check(codes.insert(std::string(entry.code)).second, "refusal codes are unique");
        Check(static_cast<std::size_t>(entry.rejection) == index, "the refusal table follows the enum order");
        Check(!entry.detail.empty() && entry.detail.size() <= kWpdAgentMaxDetailBytes, "a refusal sentence is short");
        Check(WpdAgentV2RejectionFromCode(entry.code) == entry.rejection, "refusal code round trip");
        if (index < kWpdAgentRejections.size()) {
            Check(kWpdAgentRejections[index].code == entry.code, "a v1 code keeps its name and place");
            if (entry.rejection != WpdAgentV2Rejection::WpdDualProtocolRequired) {
                Check(kWpdAgentRejections[index].detail == entry.detail, "a v1 code keeps its sentence");
            } else {
                Check(entry.detail == "the request is not the WPD dual v2 protocol for this host",
                      "the protocol identity sentence names v2");
            }
        }
    }
    Check(!WpdAgentV2RejectionFromCode("Unknown").has_value(), "an unknown refusal code");
    Check(!WpdAgentV2RejectionFromCode("").has_value(), "an empty refusal code");

    for (const auto operation : {WpdAgentV2Operation::Hello, WpdAgentV2Operation::State, WpdAgentV2Operation::Press,
                                 WpdAgentV2Operation::Frame, WpdAgentV2Operation::CompositeFrame}) {
        Check(WpdAgentV2OperationFromName(WpdAgentV2OperationName(operation)) == operation, "operation name round trip");
        Check(!WpdAgentV2SuccessCode(operation).empty(), "a success code per operation");
    }
    Check(!WpdAgentV2OperationFromName("CompositeFrame").has_value(), "operation names are case sensitive");
    for (const auto press : kWpdAgentV2Presses) {
        Check(WpdAgentV2PressFromName(WpdAgentV2PressName(press)) == press, "press name round trip");
    }
    for (const auto direction : kWpdAgentV2Directions) {
        Check(WpdAgentV2DirectionFromName(WpdAgentV2DirectionName(direction)) == direction, "direction name round trip");
    }
    Check(kWpdAgentV2Directions.size() == 6U && kWpdAgentV2StepSizes.size() == 3U && kWpdAgentV2Presses.size() == 3U,
          "table sizes");
    for (const auto size : kWpdAgentV2StepSizes) {
        Check(WpdAgentV2StepSizeFromName(WpdAgentV2StepSizeName(size)) == size, "step size name round trip");
    }
    for (const auto status : {WpdAgentV2CompositeStatus::Unavailable, WpdAgentV2CompositeStatus::Drawn,
                              WpdAgentV2CompositeStatus::NotBuilt}) {
        Check(WpdAgentV2CompositeStatusFromName(WpdAgentV2CompositeStatusName(status)) == status, "status name round trip");
    }
    for (const auto source : {WpdAgentV2PlacementSource::None, WpdAgentV2PlacementSource::FixedCondition,
                              WpdAgentV2PlacementSource::Manual}) {
        Check(WpdAgentV2PlacementSourceFromName(WpdAgentV2PlacementSourceName(source)) == source, "source name round trip");
    }
    for (const auto mark : {WpdAgentV2LevelMark::None, WpdAgentV2LevelMark::Collecting, WpdAgentV2LevelMark::BodyUnverified}) {
        Check(WpdAgentV2LevelMarkFromName(WpdAgentV2LevelMarkName(mark)) == mark, "mark name round trip");
    }
    Check(!WpdAgentV2PlacementSourceFromName("condition").has_value() &&
              !WpdAgentV2PlacementSourceFromName("hand").has_value(),
          "the earlier source names are not names of v2");
    Check(!WpdAgentV2CompositeStatusFromName("handStepped").has_value() &&
              !WpdAgentV2CompositeStatusFromName("condition").has_value(),
          "the earlier status names are not names of v2");

    Check(IsWpdAgentV2RowKind("unconfirmed") && IsWpdAgentV2RowKind(std::string(32, 'a')), "row kind shapes");
    Check(!IsWpdAgentV2RowKind("") && !IsWpdAgentV2RowKind(std::string(33, 'a')) && !IsWpdAgentV2RowKind("a b") &&
              !IsWpdAgentV2RowKind("a1") && !IsWpdAgentV2RowKind("a-b") && !IsWpdAgentV2RowKind("\xE3\x81\x82"),
          "row kind shapes that are refused");

    // The v1 header still has the v1 values that this header builds on.
    Check(kWpdAgentMaxRequestBytes == 65'536U && kWpdAgentMaxResponseBytes == 1'048'576U &&
              kWpdAgentMaxFrameBytes == 262'144U && kWpdAgentMaxFrameDimension == 1024U &&
              kWpdAgentMaxCameras == 8U && kWpdAgentMaxTextBytes == 512U && kWpdAgentMaxDetailBytes == 256U &&
              kWpdAgentPressLedgerCapacity == 1024U,
          "the v1 limits");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: wpd_camera_agent_protocol_v2_tests <v2-fixture-directory> <v1-fixture-directory>\n";
        return 2;
    }
    try {
        const std::optional<Fixtures> fixtures = LoadFixtures(argv[1]);
        if (!fixtures.has_value()) {
            std::cerr << "FAIL: the fixture index could not be read\n";
            return 1;
        }
        TestNamesAndConstants();
        TestFixtureDirectory(*fixtures);
        TestRefusalDetailTable(*fixtures);
        TestV1CodecRefusesV2(*fixtures);
        TestV2CodecRefusesV1Samples(argv[2]);
        TestRequestStages();
        TestRequestBuilder();
        TestPressLedger();
        TestJudgePress();
        TestPositionWords(*fixtures);
        TestBuilders();
        TestResponseReaderRefusals(*fixtures);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: an unexpected exception: " << error.what() << '\n';
        return 1;
    }
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "wpd camera agent protocol v2 contracts passed\n";
    return 0;
}
