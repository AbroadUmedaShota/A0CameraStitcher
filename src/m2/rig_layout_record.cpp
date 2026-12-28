// The text of a placement record (rig_placement.hpp, "The record of the placement"): one canonical form to write and one strict reader.

#include "a0/m2/experimental/rig_placement.hpp"

#include "a0/common/protocol_json.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace a0::m2::experimental {
namespace {

namespace json = a0::common::protocol_json;

struct RecordJsonFailure {
    [[noreturn]] static void Fail(std::string_view, std::string_view) {
        throw std::invalid_argument("layout record is not valid JSON");
    }
};

void RequireSequence(std::uint32_t sequence) {
    if (sequence < 1 || sequence > kMaximumRigLayoutRecordNumber) throw std::invalid_argument("layout record sequence outside 1..999999");
}

} // namespace

std::string FormatRigLayoutRecord(const RigLayoutRecord& record) {
    RequireSequence(record.sequence);
    // RigPlacementJson is {"left":{...},"right":{...}}; the record holds the same two members after its own two.
    const std::string placement = RigPlacementJson(record.placement);
    std::string text = "{\"schema\":\"";
    text += kRigLayoutRecordSchema;
    text += "\",\"sequence\":";
    text += std::to_string(record.sequence);
    text += ",";
    text += placement.substr(1);
    if (text.size() > kMaximumRigLayoutRecordBytes) throw std::invalid_argument("layout record is longer than the limit");
    // The text must read back as the record it came from.
    if (!(ParseRigLayoutRecord(text) == record)) throw std::invalid_argument("layout record does not read back");
    return text;
}

RigLayoutRecord ParseRigLayoutRecord(std::string_view text) {
    if (text.size() > kMaximumRigLayoutRecordBytes) throw std::invalid_argument("layout record is longer than the limit");
    const json::JsonValue root = json::BasicJsonParser<RecordJsonFailure, kMaximumRigLayoutRecordBytes>(text).Parse();
    if (root.kind != json::JsonKind::object || root.object.size() != 4) throw std::invalid_argument("layout record: not the four members");
    const auto schema = root.object.find("schema");
    const auto sequence = root.object.find("sequence");
    const auto left = root.object.find("left");
    const auto right = root.object.find("right");
    if (schema == root.object.end() || sequence == root.object.end() || left == root.object.end() || right == root.object.end())
        throw std::invalid_argument("layout record: a member is missing");
    if (schema->second.kind != json::JsonKind::string || schema->second.string != kRigLayoutRecordSchema)
        throw std::invalid_argument("layout record: the schema is not the one this reader knows");
    // The lexeme itself: digits only, so that "2.0", "02", "2e0", "-2" and "+2" are refused.
    const std::string& digits = sequence->second.string;
    if (sequence->second.kind != json::JsonKind::number || digits.empty() || digits.size() > 6 || digits[0] == '0')
        throw std::invalid_argument("layout record: the sequence is not a plain whole number of 1 to 999999");
    std::uint32_t value = 0;
    for (const char digit : digits) {
        if (digit < '0' || digit > '9') throw std::invalid_argument("layout record: the sequence is not a plain whole number of 1 to 999999");
        value = value * 10 + static_cast<std::uint32_t>(digit - '0');
    }
    RequireSequence(value);
    return RigLayoutRecord{value, RigPlacementOfSides(left->second, right->second)};
}

} // namespace a0::m2::experimental
