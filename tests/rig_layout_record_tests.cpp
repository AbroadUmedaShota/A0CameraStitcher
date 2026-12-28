// Contracts of the text of a placement record (a0/m2/experimental/rig_placement.hpp, "The record of the placement"): the one canonical form
// FormatRigLayoutRecord writes and the strict reader ParseRigLayoutRecord. The store that keeps the files is tested in
// rig_layout_store_tests.cpp. No camera, no file.

#include "a0/m2/experimental/rig_placement.hpp"
#include "rig_turn_cases.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace a0::m2::experimental;

int checks = 0;
int failures = 0;

void Check(bool passed, std::string_view name) {
    ++checks;
    if (passed) return;
    ++failures;
    std::cerr << "FAIL " << name << '\n';
}

template <typename Action>
bool Throws(Action&& action) {
    try {
        action();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

RigPlacement Placement(RigBody left, int left_turns, RigBody right, int right_turns) {
    return RigPlacement{PlacedCamera{left, QuarterTurns::Check(left_turns)}, PlacedCamera{right, QuarterTurns::Check(right_turns)}};
}

constexpr std::string_view kTodayText =
    R"({"schema":"a0.rig-layout.v1","sequence":1,"left":{"camera":"CAM-A","quarterTurns":0},"right":{"camera":"CAM-B","quarterTurns":0}})";
constexpr std::string_view kSwappedText =
    R"({"schema":"a0.rig-layout.v1","sequence":2,"left":{"camera":"CAM-B","quarterTurns":0},"right":{"camera":"CAM-A","quarterTurns":0}})";

void TestCanonicalText() {
    Check(FormatRigLayoutRecord(RigLayoutRecord{1, RigPlacement{}}) == kTodayText, "today's placement has the canonical text");
    Check(FormatRigLayoutRecord(RigLayoutRecord{2, SwapSides(RigPlacement{})}) == kSwappedText, "the swapped placement has the canonical text");
    Check(FormatRigLayoutRecord(RigLayoutRecord{7, Placement(RigBody::cam_b, 2, RigBody::cam_a, 2)}) ==
              R"({"schema":"a0.rig-layout.v1","sequence":7,"left":{"camera":"CAM-B","quarterTurns":2},"right":{"camera":"CAM-A","quarterTurns":2}})",
        "the members stand in the order schema, sequence, left, right, and a side in the order camera, quarterTurns");
    const std::string text = FormatRigLayoutRecord(RigLayoutRecord{1, RigPlacement{}});
    Check(text.find(' ') == std::string::npos && text.find('\n') == std::string::npos, "the canonical text has no space and no line break");
    Check(text.size() < kMaximumRigLayoutRecordBytes / 4U, "a record is far under its limit");
    Check(text.find("CAM-A") != std::string::npos && text.find("CAM-B") != std::string::npos, "the text names the two cameras by alias");
}

void TestRoundTrip() {
    int count = 0;
    for (const std::uint32_t sequence : {1U, 2U, 999U, 999999U}) {
        for (const RigBody left : {RigBody::cam_a, RigBody::cam_b}) {
            for (int left_turns = 0; left_turns < 4; ++left_turns) {
                for (int right_turns = 0; right_turns < 4; ++right_turns) {
                    const RigPlacement placement = Placement(left, left_turns, OtherBody(left), right_turns);
                    const RigLayoutRecord record{sequence, placement};
                    const std::string text = FormatRigLayoutRecord(record);
                    ++count;
                    Check(text.size() <= kMaximumRigLayoutRecordBytes, "a record fits its limit");
                    Check(ParseRigLayoutRecord(text) == record, "a record reads back as written");
                    Check(ParseRigLayoutRecord(text + "\n") == record, "a record with the closing line break reads back as written");
                    Check(FormatRigLayoutRecord(ParseRigLayoutRecord(text)) == text, "the text of a read record is the same text");
                }
            }
        }
    }
    Check(count == 4 * 2 * 4 * 4, "every placement of the two bodies was tried");
}

void TestReaderDoesNotJudgeSupport() {
    // The reader only reads. Whether the placement can be carried is the caller's question (IsSupportedPlacement), asked after the sequence is
    // compared with the file number.
    const RigPlacement turned = Placement(RigBody::cam_a, 1, RigBody::cam_b, 0);
    const std::string text = FormatRigLayoutRecord(RigLayoutRecord{3, turned});
    Check(ParseRigLayoutRecord(text).placement == turned, "a placement with counts that differ is read");
    Check(IsSupportedPlacement(turned) == kQuarterTurnPlacementsSupported, "and the support check says what the stage says");
    Check(IsSupportedPlacement(RigPlacement{}) && IsSupportedPlacement(SwapSides(RigPlacement{})), "today's and the swapped placement are carried");
    Check(IsSupportedPlacement(Placement(RigBody::cam_b, 2, RigBody::cam_a, 2)), "both bodies turned by two are carried");
    // Stage 2 carries every one of the 32 (odd counts and counts that differ included), and each reads back as written.
    Check(kQuarterTurnPlacementsSupported, "stage 2 carries quarter turns");
    int carried = 0;
    for (const RigPlacement& placement : AllPlacements()) {
        const RigLayoutRecord record{7, placement};
        carried += IsSupportedPlacement(placement) && ParseRigLayoutRecord(FormatRigLayoutRecord(record)) == record ? 1 : 0;
    }
    Check(carried == 32, "all 32 placements are carried and read back");
    for (const RigPlacement& placement : kTwelvePlacements) {
        const std::string twelve = FormatRigLayoutRecord(RigLayoutRecord{12, placement});
        Check(twelve.find("\"quarterTurns\":" + std::to_string(placement.left.turns.Count())) != std::string::npos &&
                  twelve.find("\"quarterTurns\":" + std::to_string(placement.right.turns.Count())) != std::string::npos,
            "the counts of a side are written as they are");
    }
}

void TestFormatRefusals() {
    Check(Throws([] { (void)FormatRigLayoutRecord(RigLayoutRecord{0, RigPlacement{}}); }), "sequence 0 is not written");
    Check(Throws([] { (void)FormatRigLayoutRecord(RigLayoutRecord{kMaximumRigLayoutRecordNumber + 1U, RigPlacement{}}); }),
        "sequence 1000000 is not written");
    Check(!Throws([] { (void)FormatRigLayoutRecord(RigLayoutRecord{kMaximumRigLayoutRecordNumber, RigPlacement{}}); }), "sequence 999999 is written");
    Check(Throws([] { (void)FormatRigLayoutRecord(RigLayoutRecord{1, RigPlacement{PlacedCamera{RigBody::cam_a, {}}, PlacedCamera{RigBody::cam_a, {}}}}); }),
        "one camera on both sides is not written");
}

std::string Record(std::string_view schema = "a0.rig-layout.v1", std::string_view sequence = "1",
    std::string_view left = R"({"camera":"CAM-A","quarterTurns":0})", std::string_view right = R"({"camera":"CAM-B","quarterTurns":0})") {
    return std::string("{\"schema\":\"") + std::string(schema) + "\",\"sequence\":" + std::string(sequence) + ",\"left\":" + std::string(left) +
           ",\"right\":" + std::string(right) + "}";
}

void TestParseRefusals() {
    Check(!Throws([] { (void)ParseRigLayoutRecord(Record()); }), "the base text for the refusals is read");
    const auto refused = [](const std::string& text, std::string_view name) {
        Check(Throws([&text] { (void)ParseRigLayoutRecord(text); }), name);
    };
    refused("", "an empty text");
    refused("[]", "an array");
    refused("null", "null");
    refused("{}", "an empty object");
    refused(Record("a0.rig-layout.v2"), "another schema");
    refused(Record(""), "an empty schema");
    refused(Record("a0.rig-layout.v1 "), "a schema with a space");
    // The sequence is the lexeme itself: digits only, 1 to 999999.
    for (const std::string_view sequence : {"0", "00", "01", "1.0", "1e0", "1E0", "-1", "+1", "1000000", "1000001", "9999999", "\"1\"", "true", "null", "1.5"}) {
        refused(Record("a0.rig-layout.v1", sequence), std::string("sequence ") + std::string(sequence));
    }
    // A side.
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":4})"), "four quarter turns");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":-1})"), "minus one quarter turn");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":2.0})"), "two as 2.0");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":"0"})"), "turns as a string");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":02})"), "turns as 02");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-C","quarterTurns":0})"), "a camera that is not registered");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"cam-a","quarterTurns":0})"), "a camera in lower case");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":0,"quarterTurns":0})"), "a camera that is not a string");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A"})"), "a side without turns");
    refused(Record("a0.rig-layout.v1", "1", R"({"quarterTurns":0})"), "a side without a camera");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":0,"extra":1})"), "a side with another member");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-A","quarterTurns":0,"camera":"CAM-A"})"), "a repeated member of a side");
    refused(Record("a0.rig-layout.v1", "1", R"("CAM-A")"), "a side that is a string");
    refused(Record("a0.rig-layout.v1", "1", R"({"camera":"CAM-B","quarterTurns":0})", R"({"camera":"CAM-B","quarterTurns":0})"),
        "one camera on both sides");
    // The members of the record.
    refused(R"({"schema":"a0.rig-layout.v1","sequence":1,"left":{"camera":"CAM-A","quarterTurns":0}})", "a record without the right side");
    refused(R"({"sequence":1,"left":{"camera":"CAM-A","quarterTurns":0},"right":{"camera":"CAM-B","quarterTurns":0}})", "a record without the schema");
}

void TestParseMembers() {
    // An unknown member and a repeated member of the record itself are refused, and so is anything after the value.
    const std::string base = Record();
    const std::string extra = base.substr(0, base.size() - 1) + ",\"time\":1}";
    Check(Throws([&] { (void)ParseRigLayoutRecord(extra); }), "a record with an unknown member is refused");
    const std::string repeated = base.substr(0, base.size() - 1) + ",\"sequence\":1}";
    Check(Throws([&] { (void)ParseRigLayoutRecord(repeated); }), "a record with a repeated member is refused");
    Check(Throws([&] { (void)ParseRigLayoutRecord(base + "x"); }), "a record with data after the value is refused");
    Check(Throws([&] { (void)ParseRigLayoutRecord(base + base); }), "two records in one text are refused");
    Check(Throws([&] { (void)ParseRigLayoutRecord(base.substr(0, base.size() - 1)); }), "a cut record is refused");
    Check(Throws([&] { (void)ParseRigLayoutRecord("{\"schema\":\"a0.rig-layout.v1\",\"sequence\":1,\"left\":{\"camera\":\"CAM-A\",\"quarterTurns\":0},"
                                                  "\"right\":{\"camera\":\"CAM-B\",\"quarterTurns\":0},}"); }),
        "a trailing comma is refused");
    // The members may stand in any order and the white space is free: only the strict reading of the values counts.
    const std::string reordered =
        R"({ "right": {"quarterTurns": 0, "camera": "CAM-B"}, "left": {"camera": "CAM-A", "quarterTurns": 0}, "sequence": 1, "schema": "a0.rig-layout.v1" })";
    Check(!Throws([&] { (void)ParseRigLayoutRecord(reordered); }) && ParseRigLayoutRecord(reordered) == RigLayoutRecord{1, RigPlacement{}},
        "the order of the members and the white space do not change the meaning");
}

void TestLength() {
    const std::string base = Record();
    // A text of exactly the limit reads when it is a record; one byte more is refused before it is parsed.
    std::string at_limit = base + std::string(kMaximumRigLayoutRecordBytes - base.size(), ' ');
    Check(at_limit.size() == kMaximumRigLayoutRecordBytes, "the padded record is as long as the limit");
    Check(!Throws([&] { (void)ParseRigLayoutRecord(at_limit); }), "a record of exactly 1 KiB is read");
    Check(Throws([&] { (void)ParseRigLayoutRecord(at_limit + " "); }), "a record of 1 KiB and one byte is refused");
    Check(Throws([] { (void)ParseRigLayoutRecord(std::string(kMaximumRigLayoutRecordBytes + 1U, '{')); }), "a long text of braces is refused");
}

void TestNames() {
    Check(RigLayoutRecordFileName(1) == "l000001.json", "the first record's name");
    Check(RigLayoutRecordFileName(42) == "l000042.json", "the name is six digits");
    Check(RigLayoutRecordFileName(999999) == "l999999.json", "the last record's name");
    Check(Throws([] { (void)RigLayoutRecordFileName(0); }), "no record 0");
    Check(Throws([] { (void)RigLayoutRecordFileName(1000000); }), "no record 1000000");
    Check(RigLayoutRecordNumberOf("l000001.json") == std::optional<std::uint32_t>(1U), "the number of the first record");
    Check(RigLayoutRecordNumberOf("l999999.json") == std::optional<std::uint32_t>(999999U), "the number of the last record");
    for (const std::string_view name : {"l000000.json", "l00001.json", "l0000001.json", "L000001.json", "l000001.JSON", "l000001.json ", " l000001.json",
             "l00000a.json", "l000001.txt", "r000001.json", "l000001.json.0123456789abcdef.partial", "", "l", "l000001"}) {
        Check(!RigLayoutRecordNumberOf(name).has_value(), std::string("not a record name: ") + std::string(name));
    }
    for (std::uint32_t number : {1U, 9U, 10U, 99U, 100U, 12345U, 999999U}) {
        Check(RigLayoutRecordNumberOf(RigLayoutRecordFileName(number)) == std::optional<std::uint32_t>(number), "a name reads back as its number");
    }
    Check(kRigLayoutRecordSchema == "a0.rig-layout.v1" && kRigLayoutFolderName == "wpd-rig-layouts" && kMaximumRigLayoutRecordBytes == 1024U &&
              kMaximumRigLayoutRecordNumber == 999999U,
        "the constants of the record are the ones of the agreement");
}

} // namespace

int main() {
    try {
        TestCanonicalText();
        TestRoundTrip();
        TestReaderDoesNotJudgeSupport();
        TestFormatRefusals();
        TestParseRefusals();
        TestParseMembers();
        TestLength();
        TestNames();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
