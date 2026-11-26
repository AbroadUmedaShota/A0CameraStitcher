#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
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

// Contract tests for the C++ side of `a0.camera-agent.wpd-dual.v1`.
//
// Two kinds of checks:
//   1. Every case of tests/fixtures/wpd-camera-agent-v1/index.json: the request
//      is judged the way the document says (the codec for the form of the
//      request, the press id ledger, and a small state rule that stands in for
//      the session), the expected response file is read with the strict
//      response reader, and the same response is written again by the builders
//      and compared as a JSON tree.
//   2. Table-driven refusals, limits and mutations of the fixture responses.
//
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

bool JsonEquals(const JsonValue& left, const JsonValue& right) {
    if (left.kind != right.kind) return false;
    switch (left.kind) {
    case JsonKind::object: {
        if (left.object.size() != right.object.size()) return false;
        for (const auto& [key, value] : left.object) {
            const auto found = right.object.find(key);
            if (found == right.object.end() || !JsonEquals(value, found->second)) return false;
        }
        return true;
    }
    case JsonKind::array: {
        if (left.array.size() != right.array.size()) return false;
        for (std::size_t index = 0; index < left.array.size(); ++index) {
            if (!JsonEquals(left.array[index], right.array[index])) return false;
        }
        return true;
    }
    case JsonKind::string:
    case JsonKind::number:
        return left.string == right.string;
    case JsonKind::boolean:
        return left.boolean == right.boolean;
    case JsonKind::null_value:
        return true;
    }
    return false;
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

std::optional<std::string> ReadFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::nullopt;
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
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
    for (const char* needle : {"usb#vid_", "serial", "desktop-", "/users/", "c:/"}) {
        if (lower.find(needle) != std::string::npos) return true;
    }
    static const std::regex hex64("[0-9a-f]{64}");
    static const std::regex date("[0-9]{4}[-/][0-9]{2}[-/][0-9]{2}");
    static const std::regex time("[0-9]{1,2}:[0-9]{2}:[0-9]{2}");
    return std::regex_search(lower, hex64) || std::regex_search(lower, date) ||
           std::regex_search(lower, time);
}

// The scan above on a response, with the JPEG text taken out (a base64 string
// can contain a long run of letters that are also hex digits).
bool ResponseHasLeak(const std::string& response) {
    JsonValue root = ParseJson(response);
    if (const auto payload = root.object.find("payload"); payload != root.object.end()) {
        if (const auto frame = payload->second.object.find("frameBase64");
            frame != payload->second.object.end()) {
            frame->second.string.clear();
        }
    }
    return HasLeak(Serialize(root));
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
    std::vector<FixtureCase> cases;
};

std::string StringOf(const JsonValue& object, const char* key) {
    const auto found = object.object.find(key);
    if (found == object.object.end() || found->second.kind != JsonKind::string) return {};
    return found->second.string;
}

std::optional<Fixtures> LoadFixtures(const std::filesystem::path& directory) {
    const auto text = ReadFile(directory / "index.json");
    if (!text.has_value()) return std::nullopt;
    const JsonValue root = ParseJson(*text);
    Fixtures fixtures;
    fixtures.directory = directory;

    Check(StringOf(root, "schemaVersion") == kWpdAgentSchemaVersion,
          "index schemaVersion is the schema");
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

    for (const auto& alias : root.object.at("registeredAliases").array) {
        fixtures.aliases.push_back(alias.string);
    }
    for (const auto& entry : root.object.at("cases").array) {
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
                static_cast<std::size_t>(std::stoull(
                    synthesis.object.at("padWithTrailingSpacesToTotalBytes").string))};
        }
        if (entry.object.contains("after")) {
            for (const auto& after : entry.object.at("after").array) {
                item.after.push_back(after.string);
            }
        }
        fixtures.cases.push_back(std::move(item));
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

// ---------------------------------------------------------------------------
// A reference for what the session decides (the codec does not decide these)
// ---------------------------------------------------------------------------

struct Outcome {
    bool success{};
    std::string code;
    std::string request_id;
};

Outcome Judge(
    std::string_view precondition, WpdAgentPressLedger& ledger, const std::string& request,
    const std::vector<std::string>& aliases) {
    const WpdAgentRequestParse parsed = ParseWpdAgentRequest(request, aliases);
    if (!parsed.ok) {
        return Outcome{false, std::string(WpdAgentRejectionCode(parsed.rejection)),
                       parsed.request_id};
    }
    const WpdAgentRequest& item = parsed.request;
    const auto refuse = [&item](WpdAgentRejection rejection) {
        return Outcome{false, std::string(WpdAgentRejectionCode(rejection)), item.request_id};
    };
    const auto accept = [&item]() {
        return Outcome{true, std::string(WpdAgentSuccessCode(item.operation)), item.request_id};
    };
    switch (item.operation) {
    case WpdAgentOperation::Hello:
    case WpdAgentOperation::State:
        return accept();
    case WpdAgentOperation::Press: {
        switch (ledger.Remember(item.press_id)) {
        case WpdAgentPressLedger::Outcome::AlreadySeen:
            return refuse(WpdAgentRejection::PressAlreadySeen);
        case WpdAgentPressLedger::Outcome::TableFull:
            return refuse(WpdAgentRejection::PressIdTableFull);
        case WpdAgentPressLedger::Outcome::Invalid:
            return refuse(WpdAgentRejection::InvalidPressId);
        case WpdAgentPressLedger::Outcome::Fresh:
            break;
        }
        const bool allowed = item.press == WpdAgentPress::StartLive
            ? precondition == "idle"
            : (precondition == "live" || precondition == "failed");
        return allowed ? accept() : refuse(WpdAgentRejection::PressNotAllowed);
    }
    case WpdAgentOperation::Frame: {
        const bool available = precondition == "live" ||
            (precondition == "failed" && item.camera_alias == "CAM-B");
        return available ? accept() : refuse(WpdAgentRejection::LiveViewFrameUnavailable);
    }
    }
    return refuse(WpdAgentRejection::AgentFailure);
}

// Writes the response that was read, with the builders.
std::string Rebuild(const WpdAgentResponse& response, const std::vector<std::string>& aliases) {
    if (!response.success) {
        return BuildWpdAgentRejection(
            *WpdAgentRejectionFromCode(response.result_code), response.request_id);
    }
    if (const auto* hello = std::get_if<WpdAgentHelloPayload>(&response.payload)) {
        return BuildWpdAgentHelloResponse(response.request_id, hello->cameras);
    }
    if (const auto* state = std::get_if<WpdAgentStatePayload>(&response.payload)) {
        return BuildWpdAgentStateResponse(response.request_id, *state, aliases);
    }
    if (const auto* press = std::get_if<WpdAgentPressPayload>(&response.payload)) {
        return BuildWpdAgentPressResponse(response.request_id, press->press, press->press_id);
    }
    if (const auto* frame = std::get_if<WpdAgentFramePayload>(&response.payload)) {
        return BuildWpdAgentFrameResponse(
            response.request_id, frame->camera_alias, frame->frame_number, frame->width,
            frame->height, frame->jpeg);
    }
    return {};
}

void CheckFixtureCase(const Fixtures& fixtures, const FixtureCase& item) {
    const std::string& group = item.id;

    // Cases that must run first on the same Agent.
    WpdAgentPressLedger ledger;
    for (const std::string& earlier_id : item.after) {
        const auto earlier = std::find_if(
            fixtures.cases.begin(), fixtures.cases.end(),
            [&earlier_id](const FixtureCase& candidate) { return candidate.id == earlier_id; });
        CheckNamed(earlier != fixtures.cases.end(), group, "an 'after' case exists");
        if (earlier == fixtures.cases.end()) continue;
        const Outcome before = Judge(
            earlier->precondition, ledger, RequestText(fixtures, *earlier), fixtures.aliases);
        CheckNamed(before.success == (earlier->kind == "accept"), group,
                   "an 'after' case has its own expected kind");
    }

    const std::string request = RequestText(fixtures, item);
    const Outcome outcome = Judge(item.precondition, ledger, request, fixtures.aliases);
    CheckNamed(outcome.code == item.result_code, group, "judged code is the index code");
    CheckNamed(outcome.success == (item.kind == "accept"), group, "judged kind is the index kind");

    // The request, when it can be read, is written back to the same JSON.
    if (item.request_file.has_value()) {
        const WpdAgentRequestParse parsed = ParseWpdAgentRequest(request, fixtures.aliases);
        if (parsed.ok) {
            const std::string written = BuildWpdAgentRequest(parsed.request);
            CheckNamed(JsonEquals(ParseJson(written), ParseJson(request)), group,
                       "request round trip equals the fixture");
        }
    }

    // The response file: read strictly, same facts as the judgement, and written
    // again by the builders to the same JSON.
    const std::string response_text = ReadFixture(fixtures, item.response_file);
    WpdAgentResponseExpectation expectation;
    expectation.request_id = outcome.request_id;
    expectation.registered_aliases = fixtures.aliases;
    if (outcome.success) expectation.operation = WpdAgentOperationFromName(item.operation);
    const WpdAgentResponseParse read = ParseWpdAgentResponse(response_text, expectation);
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
    CheckNamed(JsonEquals(ParseJson(rebuilt), ParseJson(response_text)), group,
               "rebuilt response equals the fixture");
    CheckNamed(!ResponseHasLeak(response_text), group, "fixture response has no path or identifier");
    CheckNamed(!ResponseHasLeak(rebuilt), group, "rebuilt response has no path or identifier");
    CheckNamed(ParseWpdAgentResponse(rebuilt, expectation).ok, group,
               "rebuilt response is accepted by the strict reader");

    if (!read.response.success) {
        const auto& refusal = std::get<WpdAgentRefusalPayload>(read.response.payload);
        const auto rejection = WpdAgentRejectionFromCode(item.result_code);
        CheckNamed(rejection.has_value() &&
                       refusal.detail == WpdAgentRejectionDetail(*rejection),
                   group, "refusal sentence is the fixed sentence of the code");
    }
}

void TestFixtureDirectory(const Fixtures& fixtures) {
    Check(fixtures.cases.size() == 18, "index has 18 cases");
    Check(fixtures.aliases == std::vector<std::string>({"CAM-A", "CAM-B"}),
          "index registers CAM-A and CAM-B");
    Check(IsValidWpdAgentAliasList(fixtures.aliases), "registered aliases are a valid list");

    std::set<std::string> referenced{"index.json", "README.md"};
    std::set<std::string> ids;
    for (const FixtureCase& item : fixtures.cases) {
        Check(ids.insert(item.id).second, "case ids are unique");
        referenced.insert(item.response_file);
        if (item.request_file.has_value()) referenced.insert(*item.request_file);
        if (item.synthesis.has_value()) referenced.insert(item.synthesis->from);
    }
    for (const auto& entry : std::filesystem::directory_iterator(fixtures.directory)) {
        const std::string name = entry.path().filename().string();
        CheckNamed(referenced.contains(name), "fixture directory", "file is referenced: " + name);
    }
    for (const FixtureCase& item : fixtures.cases) CheckFixtureCase(fixtures, item);
}

// ---------------------------------------------------------------------------
// Requests
// ---------------------------------------------------------------------------

const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};

std::string Req(
    std::string_view id_json, std::string_view operation_json, std::string_view payload_json) {
    std::string text = "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                       "\"marker\":\"WpdDual\",\"requestId\":";
    text += id_json;
    text += ",\"operation\":";
    text += operation_json;
    text += ",\"payload\":";
    text += payload_json;
    text += "}";
    return text;
}

std::string StateReq() { return Req("\"r-1\"", "\"state\"", "{}"); }

std::string PressReq(std::string_view press_json, std::string_view press_id_json) {
    std::string payload = "{\"press\":";
    payload += press_json;
    payload += ",\"pressId\":";
    payload += press_id_json;
    payload += "}";
    return Req("\"r-1\"", "\"press\"", payload);
}

std::string FrameReq(std::string_view alias_json) {
    std::string payload = "{\"cameraAlias\":";
    payload += alias_json;
    payload += "}";
    return Req("\"r-1\"", "\"frame\"", payload);
}

std::string Nested(int levels) {
    std::string text;
    for (int level = 1; level < levels; ++level) text += "{\"a\":";
    text += "{}";
    for (int level = 1; level < levels; ++level) text += "}";
    return text;
}

void ExpectRefused(
    std::string_view name, const std::string& json, WpdAgentRejection code,
    std::string_view request_id, const std::vector<std::string>& aliases = kAliases) {
    const WpdAgentRequestParse parsed = ParseWpdAgentRequest(json, aliases);
    CheckNamed(!parsed.ok, "request refused", name);
    CheckNamed(parsed.rejection == code, "request refusal code", name);
    CheckNamed(parsed.request_id == request_id, "request refusal id", name);
}

void ExpectAccepted(std::string_view name, const std::string& json) {
    const WpdAgentRequestParse parsed = ParseWpdAgentRequest(json, kAliases);
    CheckNamed(parsed.ok, "request accepted", name);
}

const std::string kGoodPressId = "0123456789abcdef0123456789abcdef";

void TestRequestStages() {
    using R = WpdAgentRejection;
    const std::string good = StateReq();

    // 0 and 1: size and JSON.
    ExpectRefused("empty", "", R::MalformedEnvelope, "rejected");
    ExpectRefused("not json", "not json", R::MalformedEnvelope, "rejected");
    ExpectRefused("root array", "[]", R::MalformedEnvelope, "rejected");
    ExpectRefused("root string", "\"x\"", R::MalformedEnvelope, "rejected");
    ExpectRefused("root number", "1", R::MalformedEnvelope, "rejected");
    ExpectRefused("truncated", good.substr(0, good.size() - 1), R::MalformedEnvelope, "rejected");
    ExpectRefused("trailing comma in the envelope",
                  Req("\"r-1\"", "\"state\"", "{}").insert(good.size() - 1, ","),
                  R::MalformedEnvelope, "rejected");
    ExpectRefused("trailing comma in the payload",
                  Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A\",}"),
                  R::MalformedEnvelope, "rejected");
    ExpectRefused("block comment before", "/* c */" + good, R::MalformedEnvelope, "rejected");
    ExpectRefused("line comment before", "// c\n" + good, R::MalformedEnvelope, "rejected");
    ExpectRefused("block comment inside",
                  Req("\"r-1\"", "\"state\"", "{/* c */}"), R::MalformedEnvelope, "rejected");
    ExpectRefused("line comment after", good + "// c", R::MalformedEnvelope, "rejected");
    ExpectRefused("byte order mark", "\xEF\xBB\xBF" + good, R::MalformedEnvelope, "rejected");
    ExpectRefused("data after the value", good + "x", R::MalformedEnvelope, "rejected");
    ExpectRefused("second value", good + good, R::MalformedEnvelope, "rejected");
    ExpectRefused("NUL after the value", good + std::string(1, '\0'), R::MalformedEnvelope,
                  "rejected");
    ExpectRefused("single quotes",
                  "{'schemaVersion':'a0.camera-agent.wpd-dual.v1'}", R::MalformedEnvelope,
                  "rejected");
    ExpectRefused("duplicate key",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"WpdDual\",\"marker\":\"WpdDual\",\"requestId\":\"r-1\","
                  "\"operation\":\"state\",\"payload\":{}}",
                  R::MalformedEnvelope, "rejected");
    ExpectRefused("raw control character in a string",
                  Req("\"r\x01\"", "\"state\"", "{}"), R::MalformedEnvelope, "rejected");

    // Depth: the envelope is level 1, the payload level 2. 32 levels pass the
    // reader (and then fail as an unexpected field); 33 do not.
    ExpectRefused("depth 32", Req("\"r-1\"", "\"state\"", Nested(31)), R::UnexpectedField, "r-1");
    ExpectRefused("depth 33", Req("\"r-1\"", "\"state\"", Nested(32)), R::MalformedEnvelope,
                  "rejected");
    ExpectRefused("depth 34", Req("\"r-1\"", "\"state\"", Nested(33)), R::MalformedEnvelope,
                  "rejected");
    ExpectRefused("depth 200", Req("\"r-1\"", "\"state\"", Nested(200)), R::MalformedEnvelope,
                  "rejected");

    // The size limit: exactly the limit is read, one more byte is not.
    {
        std::string padded = good;
        padded.append(kWpdAgentMaxRequestBytes - padded.size(), ' ');
        CheckNamed(padded.size() == kWpdAgentMaxRequestBytes, "limits", "padded to the limit");
        ExpectAccepted("exactly the size limit (trailing spaces)", padded);
        padded.push_back(' ');
        ExpectRefused("one byte over the size limit", padded, R::RequestTooLarge, "rejected");
        ExpectRefused("garbage over the size limit",
                      std::string(kWpdAgentMaxRequestBytes + 1, 'x'), R::RequestTooLarge,
                      "rejected");
        ExpectRefused("1 MiB of garbage", std::string(1'048'576, '{'), R::RequestTooLarge,
                      "rejected");
        std::string leading(kWpdAgentMaxRequestBytes - good.size(), ' ');
        leading += good;
        ExpectAccepted("exactly the size limit (leading spaces)", leading);
    }

    // White space around the value is allowed (this was the open question about
    // the shared reader: it accepts trailing white space).
    ExpectAccepted("trailing newline", good + "\n");
    ExpectAccepted("trailing CRLF", good + "\r\n");
    ExpectAccepted("trailing spaces and tabs", good + " \t \t");
    ExpectAccepted("leading white space", " \n\t" + good);
    ExpectAccepted("white space between tokens",
                   "{ \"schemaVersion\" : \"a0.camera-agent.wpd-dual.v1\" , \"simulation\" : false ,"
                   " \"marker\" : \"WpdDual\" , \"requestId\" : \"r-1\" , \"operation\" : \"state\" ,"
                   " \"payload\" : { } }");

    // 2: envelope fields.
    ExpectRefused("missing requestId",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"WpdDual\",\"operation\":\"state\",\"payload\":{}}",
                  R::UnexpectedField, "rejected");
    ExpectRefused("missing payload",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"state\"}",
                  R::UnexpectedField, "r-1");
    ExpectRefused("extra envelope field",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{},\"extra\":1}",
                  R::UnexpectedField, "r-1");
    ExpectRefused("extra envelope field wins over a wrong marker",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"Other\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{},\"extra\":1}",
                  R::UnexpectedField, "r-1");

    // 3: envelope types.
    ExpectRefused("requestId is a number", Req("1", "\"state\"", "{}"), R::InvalidFieldType,
                  "rejected");
    ExpectRefused("operation is a number", Req("\"r-1\"", "1", "{}"), R::InvalidFieldType, "r-1");
    ExpectRefused("payload is an array", Req("\"r-1\"", "\"state\"", "[]"), R::InvalidFieldType,
                  "r-1");
    ExpectRefused("payload is null", Req("\"r-1\"", "\"state\"", "null"), R::InvalidFieldType,
                  "r-1");
    ExpectRefused("simulation is a string",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":\"false\","
                  "\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::InvalidFieldType, "r-1");
    ExpectRefused("marker is null",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":null,\"requestId\":\"r-1\",\"operation\":\"state\",\"payload\":{}}",
                  R::InvalidFieldType, "r-1");
    ExpectRefused("a type error wins over a wrong marker",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":0,"
                  "\"marker\":\"Other\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::InvalidFieldType, "r-1");

    // 4: protocol identity.
    ExpectRefused("wrong schema",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v2\",\"simulation\":false,"
                  "\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("simulation true",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":true,"
                  "\"marker\":\"WpdDual\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("marker of another host",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"HardwareBinding\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("marker in another case",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"wpddual\",\"requestId\":\"r-1\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "r-1");
    ExpectRefused("wrong marker and a bad request id: the id is not echoed",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"Other\",\"requestId\":\"bad id\",\"operation\":\"state\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "rejected");
    ExpectRefused("wrong marker wins over an unknown operation",
                  "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                  "\"marker\":\"Other\",\"requestId\":\"r-1\",\"operation\":\"rewind\","
                  "\"payload\":{}}",
                  R::WpdDualProtocolRequired, "r-1");

    // 5: request id.
    ExpectRefused("empty request id", Req("\"\"", "\"state\"", "{}"), R::InvalidRequestId,
                  "rejected");
    ExpectRefused("request id with a space", Req("\"a b\"", "\"state\"", "{}"),
                  R::InvalidRequestId, "rejected");
    ExpectRefused("request id with a slash", Req("\"a/b\"", "\"state\"", "{}"),
                  R::InvalidRequestId, "rejected");
    ExpectRefused("request id with an escaped newline", Req("\"a\\nb\"", "\"state\"", "{}"),
                  R::InvalidRequestId, "rejected");
    ExpectRefused("request id with a non-ASCII letter",
                  Req("\"\xC3\xA9\"", "\"state\"", "{}"), R::InvalidRequestId, "rejected");
    ExpectRefused("request id of 129 characters",
                  Req("\"" + std::string(129, 'a') + "\"", "\"state\"", "{}"),
                  R::InvalidRequestId, "rejected");
    ExpectRefused("a bad request id wins over an unknown operation",
                  Req("\"a b\"", "\"rewind\"", "{}"), R::InvalidRequestId, "rejected");
    ExpectAccepted("request id of 128 characters",
                   Req("\"" + std::string(128, 'a') + "\"", "\"state\"", "{}"));
    ExpectAccepted("request id with dot dash underscore",
                   Req("\"A.b-c_9\"", "\"state\"", "{}"));

    // 6: operation (the payload is not looked at).
    ExpectRefused("unknown operation", Req("\"r-1\"", "\"rewind\"", "{}"),
                  R::UnsupportedOperation, "r-1");
    ExpectRefused("operation in another case", Req("\"r-1\"", "\"Hello\"", "{}"),
                  R::UnsupportedOperation, "r-1");
    ExpectRefused("operation with a trailing space", Req("\"r-1\"", "\"hello \"", "{}"),
                  R::UnsupportedOperation, "r-1");
    ExpectRefused("empty operation", Req("\"r-1\"", "\"\"", "{}"), R::UnsupportedOperation,
                  "r-1");
    ExpectRefused("a payload is ignored for an unknown operation",
                  Req("\"r-1\"", "\"rewind\"", "{\"x\":1}"), R::UnsupportedOperation, "r-1");
    ExpectRefused("an operation of the next stage is unknown",
                  Req("\"r-1\"", "\"capture\"", "{}"), R::UnsupportedOperation, "r-1");

    // 7: payload fields and types.
    ExpectRefused("hello with a field", Req("\"r-1\"", "\"hello\"", "{\"a\":1}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("state with a field", Req("\"r-1\"", "\"state\"", "{\"a\":1}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press without pressId", Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\"}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press without press", Req("\"r-1\"", "\"press\"",
                  "{\"pressId\":\"" + kGoodPressId + "\"}"), R::UnexpectedField, "r-1");
    ExpectRefused("press with an empty payload", Req("\"r-1\"", "\"press\"", "{}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press with an extra field",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"pressId\":\"" +
                      kGoodPressId + "\",\"retry\":true}"), R::UnexpectedField, "r-1");
    ExpectRefused("press with a field of another operation",
                  Req("\"r-1\"", "\"press\"", "{\"press\":\"StartLive\",\"cameraAlias\":\"CAM-A\"}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("frame without an alias", Req("\"r-1\"", "\"frame\"", "{}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("frame with an extra field",
                  Req("\"r-1\"", "\"frame\"", "{\"cameraAlias\":\"CAM-A\",\"x\":0}"),
                  R::UnexpectedField, "r-1");
    ExpectRefused("press is a number", PressReq("1", "\"" + kGoodPressId + "\""),
                  R::InvalidFieldType, "r-1");
    ExpectRefused("pressId is a number", PressReq("\"StartLive\"", "1"), R::InvalidFieldType,
                  "r-1");
    ExpectRefused("pressId is null", PressReq("\"StartLive\"", "null"), R::InvalidFieldType,
                  "r-1");
    ExpectRefused("alias is a number", FrameReq("1"), R::InvalidFieldType, "r-1");
    ExpectRefused("alias is an array", FrameReq("[\"CAM-A\"]"), R::InvalidFieldType, "r-1");
    ExpectRefused("a missing field wins over a wrong type",
                  Req("\"r-1\"", "\"press\"", "{\"press\":1}"), R::UnexpectedField, "r-1");

    // 8: values.
    for (const char* press : {"startlive", "STARTLIVE", "PauseLive", "StartLive ", "", "Start",
                              "RestartLive", "CaptureStill"}) {
        ExpectRefused(std::string("unknown press '") + press + "'",
                      PressReq(std::string("\"") + press + "\"", "\"" + kGoodPressId + "\""),
                      R::UnknownPress, "r-1");
    }
    ExpectRefused("an unknown press wins over a bad press id",
                  PressReq("\"PauseLive\"", "\"zz\""), R::UnknownPress, "r-1");
    const std::vector<std::pair<const char*, std::string>> bad_press_ids{
        {"empty", ""},
        {"31 characters", std::string(31, 'a')},
        {"33 characters", std::string(33, 'a')},
        {"upper case hex", "0123456789ABCDEF0123456789ABCDEF"},
        {"mixed case hex", "0123456789abcdef0123456789abcdeF"},
        {"all zero", std::string(32, '0')},
        {"non-hex letter", "0123456789abcdef0123456789abcdeg"},
        {"dashed guid", "01234567-89ab-cdef-0123-456789abcdef"},
        {"braced guid", "{0123456789abcdef0123456789abcdef"},
        {"leading space", " 123456789abcdef0123456789abcdef"},
        {"embedded NUL escape", std::string("0123456789abcdef0123456789abcd\\u0000f")},
    };
    for (const auto& [name, value] : bad_press_ids) {
        ExpectRefused(std::string("press id: ") + name,
                      PressReq("\"StartLive\"", "\"" + value + "\""), R::InvalidPressId, "r-1");
    }
    for (const char* alias : {"cam-a", "CAM-a", "Cam-A", "CAM-AA", "CAM-", "CAM", "", "CAM-A ",
                              " CAM-A", "CAM-Z", "CAM-0", "CAM_A", "CAM-\xEF\xBC\xA1",
                              "CAM-\\u0000", "CAM-A\\u0000", "CAM-A\\n"}) {
        ExpectRefused(std::string("alias '") + alias + "'",
                      FrameReq(std::string("\"") + alias + "\""), R::UnknownCameraAlias, "r-1");
    }
    ExpectRefused("an empty alias list registers nothing", FrameReq("\"CAM-A\""),
                  R::UnknownCameraAlias, "r-1", {});
    ExpectRefused("an alias outside a one-camera list", FrameReq("\"CAM-B\""),
                  R::UnknownCameraAlias, "r-1", {"CAM-A"});
    ExpectRefused("a malformed registered alias never matches", FrameReq("\"cam-a\""),
                  R::UnknownCameraAlias, "r-1", {"cam-a"});

    // What a good request looks like after reading.
    {
        const WpdAgentRequestParse hello = ParseWpdAgentRequest(Req("\"h-1\"", "\"hello\"", "{}"), kAliases);
        Check(hello.ok && hello.request.operation == WpdAgentOperation::Hello &&
                  hello.request.request_id == "h-1",
              "hello is read");
        const WpdAgentRequestParse press = ParseWpdAgentRequest(
            PressReq("\"StopLive\"", "\"" + kGoodPressId + "\""), kAliases);
        Check(press.ok && press.request.operation == WpdAgentOperation::Press &&
                  press.request.press == WpdAgentPress::StopLive &&
                  press.request.press_id == kGoodPressId,
              "press is read");
        const WpdAgentRequestParse frame = ParseWpdAgentRequest(FrameReq("\"CAM-B\""), kAliases);
        Check(frame.ok && frame.request.operation == WpdAgentOperation::Frame &&
                  frame.request.camera_alias == "CAM-B",
              "frame is read");
        const std::vector<std::string> eight{"CAM-A", "CAM-B", "CAM-C", "CAM-D",
                                             "CAM-E", "CAM-F", "CAM-G", "CAM-H"};
        const WpdAgentRequestParse last = ParseWpdAgentRequest(FrameReq("\"CAM-H\""), eight);
        Check(last.ok && last.request.camera_alias == "CAM-H", "the eighth alias is read");
    }
}

void TestRequestBuilder() {
    WpdAgentRequest request;
    request.request_id = "b-1";
    request.operation = WpdAgentOperation::Press;
    request.press = WpdAgentPress::StopLive;
    request.press_id = kGoodPressId;
    const std::string text = BuildWpdAgentRequest(request);
    const WpdAgentRequestParse parsed = ParseWpdAgentRequest(text, kAliases);
    Check(parsed.ok && parsed.request.press == WpdAgentPress::StopLive &&
              parsed.request.press_id == kGoodPressId && parsed.request.request_id == "b-1",
          "a built press request is read back");

    for (const WpdAgentOperation operation :
         {WpdAgentOperation::Hello, WpdAgentOperation::State}) {
        WpdAgentRequest simple;
        simple.request_id = "b-2";
        simple.operation = operation;
        const WpdAgentRequestParse back =
            ParseWpdAgentRequest(BuildWpdAgentRequest(simple), kAliases);
        Check(back.ok && back.request.operation == operation, "a built hello/state is read back");
    }
    WpdAgentRequest frame;
    frame.request_id = "b-3";
    frame.operation = WpdAgentOperation::Frame;
    frame.camera_alias = "CAM-A";
    const WpdAgentRequestParse back = ParseWpdAgentRequest(BuildWpdAgentRequest(frame), kAliases);
    Check(back.ok && back.request.camera_alias == "CAM-A", "a built frame is read back");

    const auto throws = [](const WpdAgentRequest& bad) {
        try {
            (void)BuildWpdAgentRequest(bad);
        } catch (const WpdAgentBuildError&) {
            return true;
        }
        return false;
    };
    WpdAgentRequest bad = request;
    bad.request_id = "bad id";
    Check(throws(bad), "a bad request id is not written");
    bad = request;
    bad.press_id = "0123456789ABCDEF0123456789ABCDEF";
    Check(throws(bad), "an upper case press id is not written");
    bad = frame;
    bad.camera_alias = "cam-a";
    Check(throws(bad), "a bad alias is not written");
}

void TestPressLedger() {
    WpdAgentPressLedger ledger;
    using Outcome = WpdAgentPressLedger::Outcome;
    Check(ledger.Remember(kGoodPressId) == Outcome::Fresh, "a new id is fresh");
    Check(ledger.Remember(kGoodPressId) == Outcome::AlreadySeen, "the same id is seen");
    Check(ledger.Size() == 1, "one id is remembered");
    Check(ledger.Remember("0123456789ABCDEF0123456789ABCDEF") == Outcome::Invalid,
          "an upper case id is not an id (so it cannot hide a reuse)");
    Check(ledger.Remember("") == Outcome::Invalid, "an empty id is not an id");
    Check(ledger.Size() == 1, "an invalid id is not remembered");

    WpdAgentPressLedger full;
    const auto id_of = [](std::size_t number) {
        char text[33];
        std::snprintf(text, sizeof(text), "%032zx", number + 1);
        return std::string(text);
    };
    bool all_fresh = true;
    for (std::size_t index = 0; index < kWpdAgentPressLedgerCapacity; ++index) {
        all_fresh = all_fresh && full.Remember(id_of(index)) == Outcome::Fresh;
    }
    Check(all_fresh, "the table takes its capacity");
    Check(full.Size() == kWpdAgentPressLedgerCapacity, "the table is full");
    Check(full.Remember(id_of(kWpdAgentPressLedgerCapacity)) == Outcome::TableFull,
          "a new id is refused when the table is full");
    Check(full.Size() == kWpdAgentPressLedgerCapacity, "a refused id is not remembered");
    Check(full.Remember(id_of(0)) == Outcome::AlreadySeen,
          "a remembered id is still seen when the table is full");
}

// ---------------------------------------------------------------------------
// Text, base64, disclosure scan
// ---------------------------------------------------------------------------

void TestTextRules() {
    const std::string live = "\xE3\x83\xA9\xE3\x82\xA4\xE3\x83\x96";  // katakana, valid UTF-8
    Check(IsValidWpdAgentText(live), "a katakana sentence is allowed");
    Check(IsValidWpdAgentText("CAM-A stopped"), "an ASCII sentence is allowed");
    Check(IsValidWpdAgentText(""), "an empty text is allowed by the shape rule");
    Check(IsValidWpdAgentText(std::string(512, 'x')), "512 bytes are allowed");
    Check(!IsValidWpdAgentText(std::string(513, 'x')), "513 bytes are refused");
    Check(!IsValidWpdAgentText("a\x01 b"), "a control character is refused");
    Check(!IsValidWpdAgentText(std::string("a\0b", 3)), "NUL is refused");
    Check(!IsValidWpdAgentText("a\x7F" "b"), "DEL is refused");
    Check(!IsValidWpdAgentText("a\nb"), "a line break is refused");
    Check(!IsValidWpdAgentText("a\tb"), "a tab is refused");
    Check(!IsValidWpdAgentText("\xC3\x28"), "a broken UTF-8 sequence is refused");
    Check(!IsValidWpdAgentText("\xC0\xAF"), "an overlong UTF-8 sequence is refused");
    Check(!IsValidWpdAgentText("\xED\xA0\x80"), "a UTF-8 encoded surrogate is refused");
    Check(!IsValidWpdAgentText("\xF4\x90\x80\x80"), "a code point above U+10FFFF is refused");
    Check(!IsValidWpdAgentText("\xE3\x83"), "a truncated UTF-8 sequence is refused");
    Check(!IsValidWpdAgentText("abc", 2), "the byte limit is a parameter");

    const std::vector<std::string> leaks{
        "C:\\Users\\a\\b", "see D:/data", "\\\\server\\share", "\\\\?\\usb#vid_04b0&pid_0426#x",
        "usb#vid_04b0", "/Users/name/file", "/home/name", "Serial 12345", "DESKTOP-ABC",
        std::string(64, 'a'), std::string(32, '0'), "id " + std::string(32, 'F'),
        "01234567-89ab-cdef-0123-456789abcdef", "at 2001-02-03", "on 2001/02/03", "at 12:30",
        "in 2001\xE5\xB9\xB4", "a\\b",
    };
    for (const std::string& text : leaks) {
        CheckNamed(WpdAgentTextDisclosesPathOrIdentifier(text), "disclosure scan finds", text);
        CheckNamed(!IsValidWpdAgentText(text), "text with a leak is refused", text);
    }
    const std::vector<std::string> clean{
        "stopped", "version 1.2.3", "frame 12 of 30", live, "CAM-A cannot be read",
        std::string(31, 'a'), "12:3", "2001", "1-2-3",
    };
    for (const std::string& text : clean) {
        CheckNamed(!WpdAgentTextDisclosesPathOrIdentifier(text), "disclosure scan passes", text);
    }
}

void TestBase64() {
    const std::vector<std::pair<std::string, std::string>> vectors{
        {"", ""}, {"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"}, {"foob", "Zm9vYg=="},
        {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"},
    };
    for (const auto& [plain, encoded] : vectors) {
        const std::vector<std::uint8_t> bytes(plain.begin(), plain.end());
        Check(EncodeWpdAgentBase64(bytes) == encoded, "base64 encodes the RFC 4648 vector");
        if (!plain.empty()) {
            const auto decoded = DecodeWpdAgentBase64(encoded, 1024);
            Check(decoded.has_value() && *decoded == bytes, "base64 decodes the RFC 4648 vector");
        }
    }
    const std::vector<std::string> refused{
        "", "Zg=", "Zg", "Zh==", "Zm9=", "Zg==Zg==", "Zm9v\n", "Zm9 v", " Zm9v", "Zm9v ",
        "Zm9-", "Zm9_", "Zm9v====", "=Zm9", "Z===", "====", "Zm9\xC3\xA9",
    };
    for (const std::string& text : refused) {
        CheckNamed(!DecodeWpdAgentBase64(text, 1024).has_value(), "base64 refuses", text);
    }
    Check(!DecodeWpdAgentBase64("Zm9vYmFy", 5).has_value(), "base64 honours the decoded limit");
    Check(DecodeWpdAgentBase64("Zm9vYmFy", 6).has_value(), "base64 accepts exactly the limit");

    // Every length and byte pattern survives a round trip.
    bool round_trip = true;
    for (std::size_t length = 1; length < 40; ++length) {
        std::vector<std::uint8_t> bytes(length);
        for (std::size_t index = 0; index < length; ++index) {
            bytes[index] = static_cast<std::uint8_t>((index * 37U + length * 11U) & 0xFFU);
        }
        const auto decoded = DecodeWpdAgentBase64(EncodeWpdAgentBase64(bytes), 1024);
        round_trip = round_trip && decoded.has_value() && *decoded == bytes;
    }
    Check(round_trip, "base64 round trips lengths 1 to 39");
}

// ---------------------------------------------------------------------------
// Responses
// ---------------------------------------------------------------------------

std::vector<std::uint8_t> FakeJpeg(std::size_t size) {
    std::vector<std::uint8_t> bytes(size, 0x11);
    bytes[0] = 0xFF;
    bytes[1] = 0xD8;
    bytes[size - 2] = 0xFF;
    bytes[size - 1] = 0xD9;
    return bytes;
}

WpdAgentStatePayload LiveState() {
    WpdAgentStatePayload state;
    WpdAgentCameraStatus a;
    a.alias = "CAM-A";
    a.state = WpdAgentCameraState::Live;
    a.frame_count = 12;
    a.frame_age_ms = 40;
    WpdAgentCameraStatus b = a;
    b.alias = "CAM-B";
    b.frame_count = 11;
    b.frame_age_ms = 65;
    state.cameras = {a, b};
    WpdAgentPressStatus start;
    start.press = WpdAgentPress::StartLive;
    start.allowed = false;
    start.reason = "already live";
    WpdAgentPressStatus stop;
    stop.press = WpdAgentPress::StopLive;
    stop.allowed = true;
    state.presses = {start, stop};
    return state;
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

void TestBuilders() {
    // Every refusal code: written, read back, fixed sentence, no leak.
    std::set<std::string> codes;
    for (const WpdAgentRejectionInfo& entry : kWpdAgentRejections) {
        const std::string text = BuildWpdAgentRejection(entry.rejection, "x-1");
        const WpdAgentResponseParse read = ParseWpdAgentResponse(text);
        CheckNamed(read.ok, "refusal is read", entry.code);
        CheckNamed(read.ok && !read.response.success && read.response.result_code == entry.code &&
                       read.response.request_id == "x-1",
                   "refusal fields", entry.code);
        CheckNamed(!ResponseHasLeak(text), "refusal has no leak", entry.code);
        CheckNamed(entry.detail.size() <= kWpdAgentMaxDetailBytes && !entry.detail.empty(),
                   "refusal sentence size", entry.code);
        CheckNamed(IsValidWpdAgentText(entry.detail, kWpdAgentMaxDetailBytes), "refusal sentence is text",
                   entry.code);
        CheckNamed(codes.insert(std::string(entry.code)).second, "refusal codes are unique", entry.code);
        CheckNamed(WpdAgentRejectionFromCode(entry.code) == entry.rejection, "code lookup", entry.code);
    }
    Check(codes.size() == 16, "there are 16 refusal codes");
    Check(!WpdAgentRejectionFromCode("NoSuchCode").has_value(), "an unknown code has no refusal");
    Check(JsonEquals(ParseJson(BuildWpdAgentRejection(WpdAgentRejection::UnknownPress, "bad id")),
                     ParseJson(BuildWpdAgentRejection(WpdAgentRejection::UnknownPress, "rejected"))),
          "a bad request id becomes 'rejected' in a refusal");
    Check(ParseWpdAgentResponse(
              BuildWpdAgentRejection(WpdAgentRejection::UnknownPress, std::string(300, 'a')))
              .response.request_id == "rejected",
          "an over-long request id becomes 'rejected' in a refusal");

    // Hello.
    const std::string hello = BuildWpdAgentHelloResponse("h-1", kAliases);
    const WpdAgentResponseParse hello_read = ParseWpdAgentResponse(hello);
    Check(hello_read.ok && std::get<WpdAgentHelloPayload>(hello_read.response.payload).cameras == kAliases,
          "hello is written and read");
    Check(Throws([] { (void)BuildWpdAgentHelloResponse("bad id", kAliases); }), "hello: bad id");
    Check(Throws([] { (void)BuildWpdAgentHelloResponse("h-1", {}); }), "hello: no cameras");
    Check(Throws([] { (void)BuildWpdAgentHelloResponse("h-1", {"CAM-A", "CAM-A"}); }),
          "hello: duplicate alias");
    Check(Throws([] { (void)BuildWpdAgentHelloResponse("h-1", {"cam-a"}); }), "hello: bad alias");
    Check(Throws([] {
              (void)BuildWpdAgentHelloResponse(
                  "h-1", {"CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F", "CAM-G", "CAM-H",
                          "CAM-I"});
          }),
          "hello: nine cameras");
    Check(ParseWpdAgentResponse(BuildWpdAgentHelloResponse(
                                    "h-1", {"CAM-A", "CAM-B", "CAM-C", "CAM-D", "CAM-E", "CAM-F",
                                            "CAM-G", "CAM-H"}))
              .ok,
          "hello: eight cameras");

    // State.
    const WpdAgentStatePayload live = LiveState();
    const std::string state_text = BuildWpdAgentStateResponse("s-1", live, kAliases);
    WpdAgentResponseExpectation expect_state;
    expect_state.operation = WpdAgentOperation::State;
    expect_state.request_id = "s-1";
    expect_state.registered_aliases = kAliases;
    Check(ParseWpdAgentResponse(state_text, expect_state).ok, "state is written and read");
    Check(!ResponseHasLeak(state_text), "state has no leak");

    const auto state_throws = [&live](const std::function<void(WpdAgentStatePayload&)>& mutate) {
        WpdAgentStatePayload bad = live;
        mutate(bad);
        return Throws([&bad] { (void)BuildWpdAgentStateResponse("s-1", bad, kAliases); });
    };
    Check(state_throws([](auto& s) { s.cameras[0].failure_text = "x"; }),
          "state: failure text on a live camera");
    Check(state_throws([](auto& s) { s.cameras[0].state = WpdAgentCameraState::Failed; }),
          "state: failed without a failure text");
    Check(state_throws([](auto& s) { s.cameras[0].frame_age_ms.reset(); }),
          "state: frames without an age");
    Check(state_throws([](auto& s) { s.cameras[0].frame_count = 0; }),
          "state: an age without frames");
    Check(state_throws([](auto& s) { s.presses[0].reason.clear(); }),
          "state: a refused press without a reason");
    Check(state_throws([](auto& s) { s.presses[1].reason = "x"; }),
          "state: an allowed press with a reason");
    Check(state_throws([](auto& s) { std::swap(s.presses[0], s.presses[1]); }),
          "state: presses out of order");
    Check(state_throws([](auto& s) { s.presses.pop_back(); }), "state: one press");
    Check(state_throws([](auto& s) { std::swap(s.cameras[0], s.cameras[1]); }),
          "state: cameras out of the registered order");
    Check(state_throws([](auto& s) { s.cameras.pop_back(); }),
          "state: fewer cameras than registered");
    Check(state_throws([](auto& s) { s.cameras[1].alias = "CAM-A"; }), "state: duplicate alias");
    Check(state_throws([](auto& s) { s.cameras[0].alias = "cam-a"; }), "state: bad alias");
    Check(state_throws([](auto& s) { s.cameras.clear(); }), "state: no cameras");
    Check(state_throws([](auto& s) { s.presses[0].reason = "see C:\\Users\\a"; }),
          "state: a path in a reason");
    Check(state_throws([](auto& s) { s.presses[0].reason = "\\\\?\\usb#vid_04b0"; }),
          "state: a device id in a reason");
    Check(state_throws([](auto& s) { s.presses[0].reason = std::string(64, 'a'); }),
          "state: a 64 digit hex in a reason");
    Check(state_throws([](auto& s) { s.presses[0].reason = std::string(513, 'x'); }),
          "state: a 513 byte reason");
    Check(state_throws([](auto& s) { s.presses[0].reason = "a\nb"; }),
          "state: a control character in a reason");
    Check(state_throws([](auto& s) { s.presses[0].reason = "\xC3\x28"; }),
          "state: broken UTF-8 in a reason");
    Check(state_throws([](auto& s) {
              s.cameras[0].state = WpdAgentCameraState::Failed;
              s.cameras[0].failure_text = "failed at 2001-02-03";
          }),
          "state: a date in a failure text");
    {
        WpdAgentStatePayload edge = live;
        edge.presses[0].reason = std::string(512, 'x');
        Check(ParseWpdAgentResponse(BuildWpdAgentStateResponse("s-1", edge, kAliases)).ok,
              "state: a 512 byte reason is written and read");
        WpdAgentStatePayload idle;
        for (const char* alias : {"CAM-A", "CAM-B"}) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            idle.cameras.push_back(camera);
        }
        idle.presses = {WpdAgentPressStatus{WpdAgentPress::StartLive, true, ""},
                        WpdAgentPressStatus{WpdAgentPress::StopLive, false, "not live"}};
        const WpdAgentResponseParse idle_read =
            ParseWpdAgentResponse(BuildWpdAgentStateResponse("s-2", idle, kAliases));
        Check(idle_read.ok, "state: idle is written and read");
        Check(idle_read.ok &&
                  !std::get<WpdAgentStatePayload>(idle_read.response.payload)
                       .cameras[0].frame_age_ms.has_value(),
              "state: an idle camera has a null age");
    }

    // Press.
    const std::string press_text =
        BuildWpdAgentPressResponse("p-1", WpdAgentPress::StopLive, kGoodPressId);
    WpdAgentResponseExpectation expect_press;
    expect_press.operation = WpdAgentOperation::Press;
    expect_press.request_id = "p-1";
    expect_press.press = WpdAgentPress::StopLive;
    expect_press.press_id = kGoodPressId;
    Check(ParseWpdAgentResponse(press_text, expect_press).ok, "press is written and read");
    expect_press.press = WpdAgentPress::StartLive;
    Check(!ParseWpdAgentResponse(press_text, expect_press).ok,
          "press: another press than the one sent is a violation");
    expect_press.press = WpdAgentPress::StopLive;
    expect_press.press_id = std::string(32, '1');
    Check(!ParseWpdAgentResponse(press_text, expect_press).ok,
          "press: another id than the one sent is a violation");
    Check(Throws([] { (void)BuildWpdAgentPressResponse("p-1", WpdAgentPress::StartLive, "zz"); }),
          "press: a bad press id");
    Check(Throws([] {
              (void)BuildWpdAgentPressResponse(
                  "p-1", WpdAgentPress::StartLive, "0123456789ABCDEF0123456789ABCDEF");
          }),
          "press: an upper case press id");

    // Frame.
    const std::vector<std::uint8_t> small = FakeJpeg(64);
    const std::string frame_text = BuildWpdAgentFrameResponse("f-1", "CAM-B", 7, 640, 480, small);
    WpdAgentResponseExpectation expect_frame;
    expect_frame.operation = WpdAgentOperation::Frame;
    expect_frame.request_id = "f-1";
    expect_frame.camera_alias = "CAM-B";
    expect_frame.registered_aliases = kAliases;
    const WpdAgentResponseParse frame_read = ParseWpdAgentResponse(frame_text, expect_frame);
    Check(frame_read.ok, "frame is written and read");
    if (frame_read.ok) {
        const auto& frame = std::get<WpdAgentFramePayload>(frame_read.response.payload);
        Check(frame.jpeg == small && frame.frame_number == 7 && frame.width == 640 &&
                  frame.height == 480 && frame.camera_alias == "CAM-B",
              "frame fields survive a round trip");
    }
    expect_frame.camera_alias = "CAM-A";
    Check(!ParseWpdAgentResponse(frame_text, expect_frame).ok,
          "frame: another camera than the one asked for is a violation");

    const std::vector<std::uint8_t> biggest = FakeJpeg(kWpdAgentMaxFrameBytes);
    const std::string biggest_text =
        BuildWpdAgentFrameResponse("f-2", "CAM-A", 2'147'483'647U, 1024, 1024, biggest);
    Check(biggest_text.size() <= kWpdAgentMaxResponseBytes, "the largest frame fits one response");
    const WpdAgentResponseParse biggest_read = ParseWpdAgentResponse(biggest_text);
    Check(biggest_read.ok &&
              std::get<WpdAgentFramePayload>(biggest_read.response.payload).jpeg == biggest,
          "a frame of exactly 262,144 bytes is written and read");
    Check(Throws([] { (void)BuildWpdAgentFrameResponse(
                          "f-3", "CAM-A", 1, 16, 16, FakeJpeg(kWpdAgentMaxFrameBytes + 1)); }),
          "frame: 262,145 bytes");
    Check(Throws([&small] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 0, 16, 16, small); }),
          "frame: number 0");
    Check(Throws([&small] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 0, 16, small); }),
          "frame: width 0");
    Check(Throws([&small] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 16, 1025, small); }),
          "frame: height 1025");
    Check(Throws([&small] { (void)BuildWpdAgentFrameResponse("f-3", "cam-a", 1, 16, 16, small); }),
          "frame: bad alias");
    Check(Throws([&small] { (void)BuildWpdAgentFrameResponse("bad id", "CAM-A", 1, 16, 16, small); }),
          "frame: bad request id");
    Check(Throws([] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 16, 16, {}); }),
          "frame: no bytes");
    {
        std::vector<std::uint8_t> no_soi = small;
        no_soi[0] = 0x00;
        Check(Throws([&no_soi] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 16, 16, no_soi); }),
              "frame: no SOI");
        std::vector<std::uint8_t> no_eoi = small;
        no_eoi.back() = 0x00;
        Check(Throws([&no_eoi] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 16, 16, no_eoi); }),
              "frame: no EOI");
        std::vector<std::uint8_t> three = {0xFF, 0xD8, 0xD9};
        Check(Throws([&three] { (void)BuildWpdAgentFrameResponse("f-3", "CAM-A", 1, 16, 16, three); }),
              "frame: three bytes");
    }
}

// A response with the JPEG text and byte count written by hand, so that the
// reader sees what a builder would refuse to write.
std::string HandFrame(
    std::string_view alias, std::string_view number, std::string_view width,
    std::string_view height, std::string_view bytes, std::string_view base64) {
    std::string text = "{\"schemaVersion\":\"a0.camera-agent.wpd-dual.v1\",\"simulation\":false,"
                       "\"marker\":\"WpdDual\",\"requestId\":\"f-1\",\"success\":true,"
                       "\"resultCode\":\"LiveFrame\",\"payload\":{\"cameraAlias\":\"";
    text += alias;
    text += "\",\"frameNumber\":";
    text += number;
    text += ",\"width\":";
    text += width;
    text += ",\"height\":";
    text += height;
    text += ",\"frameBytes\":";
    text += bytes;
    text += ",\"frameBase64\":\"";
    text += base64;
    text += "\"}}";
    return text;
}

void TestResponseReaderRefusals(const Fixtures& fixtures) {
    const auto load = [&fixtures](const std::string& name) {
        return ParseJson(ReadFixture(fixtures, name));
    };
    const JsonValue hello = load("hello.response.json");
    const JsonValue state = load("state-live.response.json");
    const JsonValue press = load("press-start.response.json");
    const JsonValue frame = load("frame.response.json");
    const JsonValue refusal = load("refuse-alias-case.response.json");

    WpdAgentResponseExpectation expectation;
    expectation.registered_aliases = fixtures.aliases;

    // The untouched fixtures are accepted.
    for (const JsonValue* base : {&hello, &state, &press, &frame, &refusal}) {
        Check(ParseWpdAgentResponse(Serialize(*base), expectation).ok,
              "an untouched fixture response is accepted");
    }

    struct Mutation {
        const char* name;
        const JsonValue* base;
        std::function<void(JsonValue&)> change;
    };
    const auto cameras = [](JsonValue& root) -> std::vector<JsonValue>& {
        return root.object["payload"].object["cameras"].array;
    };
    const auto presses = [](JsonValue& root) -> std::vector<JsonValue>& {
        return root.object["payload"].object["presses"].array;
    };
    const auto payload = [](JsonValue& root) -> JsonValue& { return root.object["payload"]; };

    const std::vector<Mutation> mutations{
        // Envelope.
        {"extra envelope field", &state, [](JsonValue& r) { r.object["extra"] = Num("1"); }},
        {"missing marker", &state, [](JsonValue& r) { r.object.erase("marker"); }},
        {"missing success", &state, [](JsonValue& r) { r.object.erase("success"); }},
        {"another schema", &state, [](JsonValue& r) { r.object["schemaVersion"] = Str("x"); }},
        {"simulation true", &state, [](JsonValue& r) { r.object["simulation"] = Bool(true); }},
        {"another marker", &state, [](JsonValue& r) { r.object["marker"] = Str("Hardware"); }},
        {"bad request id", &state, [](JsonValue& r) { r.object["requestId"] = Str("bad id"); }},
        {"request id of another request", &state,
         [](JsonValue& r) { r.object["requestId"] = Str("other"); }},
        {"success is a string", &state, [](JsonValue& r) { r.object["success"] = Str("true"); }},
        {"payload is null", &state, [](JsonValue& r) { r.object["payload"] = JsonValue{}; }},
        {"unknown success code", &state,
         [](JsonValue& r) { r.object["resultCode"] = Str("AgentStates"); }},
        {"success with a refusal code", &state,
         [](JsonValue& r) { r.object["resultCode"] = Str("PressNotAllowed"); }},
        {"the code of another operation", &state,
         [](JsonValue& r) { r.object["resultCode"] = Str("AgentHello"); }},
        // State payload.
        {"state: extra payload field", &state,
         [&](JsonValue& r) { payload(r).object["extra"] = Num("1"); }},
        {"state: extra camera field", &state,
         [&](JsonValue& r) { cameras(r)[0].object["extra"] = Num("1"); }},
        {"state: missing camera field", &state,
         [&](JsonValue& r) { cameras(r)[0].object.erase("failureText"); }},
        {"state: unknown camera state", &state,
         [&](JsonValue& r) { cameras(r)[0].object["state"] = Str("paused"); }},
        {"state: camera state in another case", &state,
         [&](JsonValue& r) { cameras(r)[0].object["state"] = Str("Live"); }},
        {"state: frame count as a string", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Str("12"); }},
        {"state: frame count with a fraction", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Num("1.5"); }},
        {"state: frame count with an exponent", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Num("1e1"); }},
        {"state: negative frame count", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Num("-1"); }},
        {"state: frame count above the range", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Num("2147483648"); }},
        {"state: null age with frames", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameAgeMs"] = Null(); }},
        {"state: age as a string", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameAgeMs"] = Str("40"); }},
        {"state: age with no frames", &state,
         [&](JsonValue& r) { cameras(r)[0].object["frameCount"] = Num("0"); }},
        {"state: failure text on a live camera", &state,
         [&](JsonValue& r) { cameras(r)[0].object["failureText"] = Str("x"); }},
        {"state: failed without a failure text", &state,
         [&](JsonValue& r) { cameras(r)[0].object["state"] = Str("failed"); }},
        {"state: failure text with a path", &state,
         [&](JsonValue& r) {
             cameras(r)[0].object["state"] = Str("failed");
             cameras(r)[0].object["failureText"] = Str("cannot open C:\\data\\x");
         }},
        {"state: cameras swapped", &state,
         [&](JsonValue& r) { std::swap(cameras(r)[0], cameras(r)[1]); }},
        {"state: duplicate camera", &state,
         [&](JsonValue& r) { cameras(r)[1].object["alias"] = Str("CAM-A"); }},
        {"state: camera not registered", &state,
         [&](JsonValue& r) { cameras(r)[1].object["alias"] = Str("CAM-C"); }},
        {"state: no cameras", &state, [&](JsonValue& r) { cameras(r).clear(); }},
        {"state: nine cameras", &state,
         [&](JsonValue& r) {
             for (int index = 0; index < 7; ++index) cameras(r).push_back(cameras(r)[0]);
         }},
        {"state: presses swapped", &state,
         [&](JsonValue& r) { std::swap(presses(r)[0], presses(r)[1]); }},
        {"state: a third press", &state,
         [&](JsonValue& r) { presses(r).push_back(presses(r)[0]); }},
        {"state: unknown press", &state,
         [&](JsonValue& r) { presses(r)[0].object["press"] = Str("PauseLive"); }},
        {"state: allowed as a string", &state,
         [&](JsonValue& r) { presses(r)[0].object["allowed"] = Str("false"); }},
        {"state: refused press without a reason", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str(""); }},
        {"state: allowed press with a reason", &state,
         [&](JsonValue& r) { presses(r)[1].object["reason"] = Str("x"); }},
        {"state: reason with a device id", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str("usb#vid_04b0&pid_0426"); }},
        {"state: reason with a 64 digit hex", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str(std::string(64, 'a')); }},
        {"state: reason with a date", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str("since 2001-02-03"); }},
        {"state: reason of 513 bytes", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str(std::string(513, 'x')); }},
        {"state: reason with a control character", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str("a\x01 b"); }},
        {"state: reason with broken UTF-8", &state,
         [&](JsonValue& r) { presses(r)[0].object["reason"] = Str("\xC3\x28"); }},
        // Hello payload.
        {"hello: stage 2", &hello, [&](JsonValue& r) { payload(r).object["stage"] = Num("2"); }},
        {"hello: stage as a string", &hello,
         [&](JsonValue& r) { payload(r).object["stage"] = Str("1"); }},
        {"hello: extra field", &hello, [&](JsonValue& r) { payload(r).object["extra"] = Num("1"); }},
        {"hello: no cameras", &hello,
         [&](JsonValue& r) { payload(r).object["cameras"].array.clear(); }},
        {"hello: duplicate cameras", &hello,
         [&](JsonValue& r) { payload(r).object["cameras"].array[1] = Str("CAM-A"); }},
        {"hello: camera that is not a string", &hello,
         [&](JsonValue& r) { payload(r).object["cameras"].array[1] = Num("1"); }},
        {"hello: lower case camera", &hello,
         [&](JsonValue& r) { payload(r).object["cameras"].array[1] = Str("cam-b"); }},
        {"hello: presses reversed", &hello,
         [&](JsonValue& r) {
             std::swap(payload(r).object["presses"].array[0], payload(r).object["presses"].array[1]);
         }},
        {"hello: one press", &hello,
         [&](JsonValue& r) { payload(r).object["presses"].array.pop_back(); }},
        // Press payload.
        {"press: unknown press", &press,
         [&](JsonValue& r) { payload(r).object["press"] = Str("PauseLive"); }},
        {"press: upper case id", &press,
         [&](JsonValue& r) { payload(r).object["pressId"] = Str(std::string(32, 'A')); }},
        {"press: extra field", &press, [&](JsonValue& r) { payload(r).object["extra"] = Num("1"); }},
        {"press: missing id", &press, [&](JsonValue& r) { payload(r).object.erase("pressId"); }},
        // Frame payload.
        {"frame: extra field", &frame, [&](JsonValue& r) { payload(r).object["extra"] = Num("1"); }},
        {"frame: missing field", &frame, [&](JsonValue& r) { payload(r).object.erase("height"); }},
        {"frame: byte count one less", &frame,
         [&](JsonValue& r) { payload(r).object["frameBytes"] = Num("646"); }},
        {"frame: byte count one more", &frame,
         [&](JsonValue& r) { payload(r).object["frameBytes"] = Num("648"); }},
        {"frame: byte count 0", &frame,
         [&](JsonValue& r) { payload(r).object["frameBytes"] = Num("0"); }},
        {"frame: byte count above the limit", &frame,
         [&](JsonValue& r) { payload(r).object["frameBytes"] = Num("262145"); }},
        {"frame: number 0", &frame, [&](JsonValue& r) { payload(r).object["frameNumber"] = Num("0"); }},
        {"frame: number with a fraction", &frame,
         [&](JsonValue& r) { payload(r).object["frameNumber"] = Num("1.0"); }},
        {"frame: number as a string", &frame,
         [&](JsonValue& r) { payload(r).object["frameNumber"] = Str("12"); }},
        {"frame: width 0", &frame, [&](JsonValue& r) { payload(r).object["width"] = Num("0"); }},
        {"frame: width 1025", &frame, [&](JsonValue& r) { payload(r).object["width"] = Num("1025"); }},
        {"frame: height 0", &frame, [&](JsonValue& r) { payload(r).object["height"] = Num("0"); }},
        {"frame: height 1025", &frame,
         [&](JsonValue& r) { payload(r).object["height"] = Num("1025"); }},
        {"frame: lower case alias", &frame,
         [&](JsonValue& r) { payload(r).object["cameraAlias"] = Str("cam-a"); }},
        {"frame: alias not registered", &frame,
         [&](JsonValue& r) { payload(r).object["cameraAlias"] = Str("CAM-Z"); }},
        {"frame: data is not a string", &frame,
         [&](JsonValue& r) { payload(r).object["frameBase64"] = Num("1"); }},
        {"frame: data with a space", &frame,
         [&](JsonValue& r) {
             std::string& data = payload(r).object["frameBase64"].string;
             data.insert(8, " ");
         }},
        {"frame: data with a line break", &frame,
         [&](JsonValue& r) {
             std::string& data = payload(r).object["frameBase64"].string;
             data.insert(8, "\n");
         }},
        {"frame: data with a URL-safe character", &frame,
         [&](JsonValue& r) { payload(r).object["frameBase64"].string[3] = '-'; }},
        {"frame: data without its padding", &frame,
         [&](JsonValue& r) {
             std::string& data = payload(r).object["frameBase64"].string;
             while (!data.empty() && data.back() == '=') data.pop_back();
         }},
        {"frame: data truncated by 4 characters", &frame,
         [&](JsonValue& r) {
             std::string& data = payload(r).object["frameBase64"].string;
             data.resize(data.size() - 4);
         }},
        {"frame: data without SOI", &frame,
         [&](JsonValue& r) { payload(r).object["frameBase64"].string.replace(0, 4, "AAAA"); }},
    };
    for (const Mutation& mutation : mutations) {
        JsonValue changed = *mutation.base;
        mutation.change(changed);
        WpdAgentResponseExpectation expect = expectation;
        expect.request_id = "";  // the id is checked in its own cases below
        if (std::string_view(mutation.name) == "request id of another request") {
            expect.request_id = "wd-0002";
        }
        const WpdAgentResponseParse read = ParseWpdAgentResponse(Serialize(changed), expect);
        CheckNamed(!read.ok, "response violation", mutation.name);
        CheckNamed(read.violation.empty() == read.ok, "response violation has a reason", mutation.name);
    }

    // The two sizes and the EOI, which a JSON mutation cannot reach.
    const std::string good_data = EncodeWpdAgentBase64(FakeJpeg(8));
    Check(ParseWpdAgentResponse(HandFrame("CAM-A", "1", "16", "16", "8", good_data)).ok,
          "a hand-written frame response is accepted");
    {
        std::vector<std::uint8_t> bytes = FakeJpeg(8);
        bytes.back() = 0x00;
        Check(!ParseWpdAgentResponse(
                   HandFrame("CAM-A", "1", "16", "16", "8", EncodeWpdAgentBase64(bytes)))
                   .ok,
              "a frame without EOI is a violation");
        bytes = FakeJpeg(8);
        bytes[1] = 0xD9;
        Check(!ParseWpdAgentResponse(
                   HandFrame("CAM-A", "1", "16", "16", "8", EncodeWpdAgentBase64(bytes)))
                   .ok,
              "a frame without SOI is a violation");
        bytes = {0xFF, 0xD8, 0xD9};
        Check(!ParseWpdAgentResponse(
                   HandFrame("CAM-A", "1", "16", "16", "3", EncodeWpdAgentBase64(bytes)))
                   .ok,
              "a frame shorter than SOI plus EOI is a violation");
        bytes = FakeJpeg(kWpdAgentMaxFrameBytes + 1);
        Check(!ParseWpdAgentResponse(
                   HandFrame("CAM-A", "1", "16", "16", "262145", EncodeWpdAgentBase64(bytes)))
                   .ok,
              "a frame of 262,145 bytes is a violation");
        bytes = FakeJpeg(kWpdAgentMaxFrameBytes);
        Check(ParseWpdAgentResponse(
                  HandFrame("CAM-A", "1", "1024", "1024", "262144", EncodeWpdAgentBase64(bytes)))
                  .ok,
              "a frame of 262,144 bytes at 1024x1024 is accepted");
    }
    Check(!ParseWpdAgentResponse(HandFrame("CAM-A", "01", "16", "16", "8", good_data)).ok,
          "a number with a leading zero is a violation");
    Check(!ParseWpdAgentResponse(HandFrame("CAM-A", "-1", "16", "16", "8", good_data)).ok,
          "a negative number is a violation");

    // Refusals.
    const std::vector<Mutation> refusal_mutations{
        {"refusal: unknown code", &refusal,
         [](JsonValue& r) { r.object["resultCode"] = Str("SomethingElse"); }},
        {"refusal: a success code", &refusal,
         [](JsonValue& r) { r.object["resultCode"] = Str("LiveFrame"); }},
        {"refusal: extra payload field", &refusal,
         [&](JsonValue& r) { payload(r).object["extra"] = Num("1"); }},
        {"refusal: no detail", &refusal, [&](JsonValue& r) { payload(r).object.clear(); }},
        {"refusal: empty detail", &refusal,
         [&](JsonValue& r) { payload(r).object["detail"] = Str(""); }},
        {"refusal: detail is a number", &refusal,
         [&](JsonValue& r) { payload(r).object["detail"] = Num("1"); }},
        {"refusal: detail with a path", &refusal,
         [&](JsonValue& r) { payload(r).object["detail"] = Str("cannot open C:\\x"); }},
        {"refusal: detail with a device id", &refusal,
         [&](JsonValue& r) { payload(r).object["detail"] = Str("usb#vid_04b0"); }},
        {"refusal: detail of 257 bytes", &refusal,
         [&](JsonValue& r) { payload(r).object["detail"] = Str(std::string(257, 'x')); }},
        {"refusal: a success flag with a refusal code", &refusal,
         [](JsonValue& r) { r.object["success"] = Bool(true); }},
    };
    for (const Mutation& mutation : refusal_mutations) {
        JsonValue changed = *mutation.base;
        mutation.change(changed);
        CheckNamed(!ParseWpdAgentResponse(Serialize(changed), expectation).ok,
                   "response violation", mutation.name);
    }
    {
        JsonValue edge = refusal;
        edge.object["payload"].object["detail"] = Str(std::string(256, 'x'));
        Check(ParseWpdAgentResponse(Serialize(edge)).ok, "a refusal sentence of 256 bytes is accepted");
    }

    // Expectations.
    {
        WpdAgentResponseExpectation wrong_operation;
        wrong_operation.operation = WpdAgentOperation::Frame;
        Check(!ParseWpdAgentResponse(Serialize(state), wrong_operation).ok,
              "a success of another operation is a violation");
        WpdAgentResponseExpectation wrong_id;
        wrong_id.request_id = "wd-9999";
        Check(!ParseWpdAgentResponse(Serialize(state), wrong_id).ok,
              "a success with another request id is a violation");
        Check(!ParseWpdAgentResponse(Serialize(refusal), wrong_id).ok,
              "a refusal with another request id is a violation");
        JsonValue rejected = refusal;
        rejected.object["requestId"] = Str("rejected");
        Check(ParseWpdAgentResponse(Serialize(rejected), wrong_id).ok,
              "a refusal with the id 'rejected' is accepted");
        JsonValue rejected_success = state;
        rejected_success.object["requestId"] = Str("rejected");
        Check(!ParseWpdAgentResponse(Serialize(rejected_success), wrong_id).ok,
              "a success with the id 'rejected' is a violation");
        WpdAgentResponseExpectation another_list;
        another_list.registered_aliases = {"CAM-A", "CAM-C"};
        Check(!ParseWpdAgentResponse(Serialize(state), another_list).ok,
              "a state that differs from the registered list is a violation");
        Check(!ParseWpdAgentResponse(Serialize(hello), another_list).ok,
              "a hello that differs from the expected list is a violation");
    }

    // Reader limits.
    Check(!ParseWpdAgentResponse("").ok, "an empty response is a violation");
    Check(!ParseWpdAgentResponse("[]").ok, "an array response is a violation");
    Check(!ParseWpdAgentResponse(std::string(kWpdAgentMaxResponseBytes + 1, ' ')).ok,
          "a response over 1 MiB is a violation");
    Check(!ParseWpdAgentResponse(Serialize(state) + "// c").ok, "a comment after a response is a violation");
    Check(!ParseWpdAgentResponse(Serialize(state) + "x").ok, "data after a response is a violation");
    {
        const std::string text = Serialize(state);
        Check(ParseWpdAgentResponse(text + "\n").ok, "a response with a trailing newline is accepted");
        std::string duplicate = text;
        duplicate.insert(1, "\"marker\":\"WpdDual\",");
        Check(!ParseWpdAgentResponse(duplicate).ok, "a response with a duplicate key is a violation");
    }
    {
        // Parse errors do not repeat the response.
        const WpdAgentResponseParse bad = ParseWpdAgentResponse("C:\\secret\\path");
        Check(!bad.ok && bad.violation.find("secret") == std::string::npos &&
                  bad.violation.find("C:") == std::string::npos,
              "a violation does not repeat the input");
    }
}

// ---------------------------------------------------------------------------
// Names and constants
// ---------------------------------------------------------------------------

void TestNamesAndConstants() {
    Check(kWpdAgentSchemaVersion == "a0.camera-agent.wpd-dual.v1", "schema name");
    Check(kWpdAgentMarker == "WpdDual", "marker name");
    Check(kWpdAgentMaxRequestBytes == 65'536, "request limit is 64 KiB");
    Check(kWpdAgentMaxResponseBytes == 1'048'576, "response limit is 1 MiB");
    Check(kWpdAgentMaxFrameBytes == 262'144, "frame limit is 256 KiB");
    for (const WpdAgentOperation operation :
         {WpdAgentOperation::Hello, WpdAgentOperation::State, WpdAgentOperation::Press,
          WpdAgentOperation::Frame}) {
        Check(WpdAgentOperationFromName(WpdAgentOperationName(operation)) == operation,
              "operation names round trip");
        Check(!WpdAgentSuccessCode(operation).empty(), "every operation has a success code");
    }
    for (const WpdAgentPress press : {WpdAgentPress::StartLive, WpdAgentPress::StopLive}) {
        Check(WpdAgentPressFromName(WpdAgentPressName(press)) == press, "press names round trip");
    }
    for (const WpdAgentCameraState state :
         {WpdAgentCameraState::Stopped, WpdAgentCameraState::Starting, WpdAgentCameraState::Live,
          WpdAgentCameraState::Stopping, WpdAgentCameraState::Failed}) {
        Check(WpdAgentCameraStateFromName(WpdAgentCameraStateName(state)) == state,
              "camera state names round trip");
    }
    Check(!WpdAgentOperationFromName("Hello").has_value(), "operation names are case sensitive");
    Check(!WpdAgentPressFromName("startlive").has_value(), "press names are case sensitive");
    Check(IsWpdAgentCameraAlias("CAM-A") && IsWpdAgentCameraAlias("CAM-Z"), "alias shape");
    Check(!IsWpdAgentCameraAlias("CAM-a") && !IsWpdAgentCameraAlias("CAM-AA"), "alias shape refusals");
    Check(IsWpdAgentPressId(kGoodPressId) && !IsWpdAgentPressId(std::string(32, '0')), "press id shape");
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: wpd_camera_agent_protocol_tests <fixture-directory>\n";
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
        TestRequestStages();
        TestRequestBuilder();
        TestPressLedger();
        TestTextRules();
        TestBase64();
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
    std::cout << "wpd camera agent protocol contracts passed\n";
    return 0;
}
