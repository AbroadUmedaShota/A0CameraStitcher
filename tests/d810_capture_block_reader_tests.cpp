#include "a0/phase0/experimental/d810_capture_block_reader.hpp"

#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {
using a0::phase0::experimental::D810CaptureBlock;
using a0::phase0::experimental::ParseD810Journal;
using a0::phase0::experimental::SettingsWriteHoldsCapture;
using Block = D810CaptureBlock;

bool CheckDecision(std::string_view name, std::optional<std::string_view> record,
    bool location_readable, Block expected) {
    const auto decision = SettingsWriteHoldsCapture(record, location_readable);
    if (decision.block == expected && decision.BlocksCapture() == (expected != Block::None)) return true;
    std::cerr << name << ": expected capture block " << static_cast<int>(expected)
        << ", got " << static_cast<int>(decision.block) << '\n';
    return false;
}

struct JournalCase {
    const char* name;
    std::string bytes;
    Block expected;
};

bool CheckReadableJournals() {
    const std::string op = "a0sw1 op=00000000000000a1 ";
    const std::string next = "a0sw1 op=00000000000000a2 ";
    const auto plan = op + "ev=plan t=x source=copy steps=1\n";
    const auto chosen = op + "ev=plan t=x source=chosen steps=2\n";
    const auto step_b = op + "ev=step i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x0040\n";
    const auto step_a = op + "ev=step i=1 alias=CAM-A item=iso code=0x500f before=0x0040 value=0x00c8\n";
    const auto result = op + "ev=result i=0 readback=0x0040 verdict=match\n";
    const auto match = op + "ev=end t=x verdict=match sent=1 reason=none\n";
    const auto mismatch = op + "ev=end t=x verdict=mismatch sent=1 reason=x\n";
    const auto unknown = op + "ev=end t=x verdict=unknown sent=1 reason=x\n";
    const auto not_sent = op + "ev=end t=x verdict=not_sent sent=0 reason=x\n";
    const std::string reread_match = "a0sw1 ev=reread t=x verdict=match\n";
    const std::string reread_mismatch = "a0sw1 ev=reread t=x verdict=mismatch\n";
    const auto matched = plan + step_b + result + match;
    std::string crlf;
    for (const char ch : matched) {
        if (ch == '\n') crlf += '\r';
        crlf += ch;
    }

    const std::vector<JournalCase> cases{
        {"plan alone", plan, Block::Unconfirmed},
        {"plan and step with no end", plan + step_b, Block::Unconfirmed},
        {"aborted before sending", plan + not_sent, Block::None},
        {"contradictory not-sent count", plan + op + "ev=end t=x verdict=not_sent sent=1 reason=x\n", Block::Unconfirmed},
        {"verified match", matched, Block::None},
        {"mismatch", plan + step_b + mismatch, Block::Mismatch},
        {"unknown result", plan + step_b + unknown, Block::Unknown},
        {"unrecognized event", plan + op + "ev=other\n", Block::Unconfirmed},
        {"unrecognized line", "unrecognized\n", Block::Unconfirmed},
        {"torn plan", op + "ev=pl", Block::Unconfirmed},
        {"torn step", plan + op + "ev=step i=0 alias=CAM-B item=iso co", Block::Unconfirmed},
        {"torn end", plan + step_b + op + "ev=end t=x ver", Block::Unconfirmed},
        {"extra plan field", op + "ev=plan t=x source=copy steps=1 extra=x\n" + not_sent, Block::Unconfirmed},
        {"unknown plan source", op + "ev=plan t=x source=other steps=1\n" + not_sent, Block::Unconfirmed},
        {"step before its plan", step_b + plan + not_sent, Block::Unconfirmed},
        {"end from another operation", plan + next + "ev=end t=x verdict=match sent=1 reason=none\n", Block::Unconfirmed},
        {"byte order mark", std::string("\xEF\xBB\xBF") + matched, Block::Unconfirmed},
        {"CRLF line ends", crlf, Block::None},
        {"matching reread releases a torn operation", op + "ev=pl\n" + reread_match, Block::None},
        {"mismatching reread leaves mismatch", plan + step_b + mismatch + reread_mismatch, Block::Mismatch},
        {"mismatching reread qualifies an open operation", plan + step_b + reread_mismatch, Block::Mismatch},
        {"matching reread releases an open operation", plan + step_b + reread_mismatch + reread_match, Block::None},
        {"chosen plan with both cameras", chosen + step_b + step_a + mismatch, Block::Mismatch},
        {"repeated chosen step damages history", chosen + step_b + step_b + mismatch, Block::Mismatch},
        {"missing chosen step damages history", chosen + step_b + mismatch, Block::Mismatch},
        {"operation matches while earlier mismatch still holds",
            plan + step_b + mismatch + next + "ev=plan t=x source=copy steps=0\n" +
                next + "ev=end t=x verdict=match sent=0 reason=none\n", Block::Mismatch},
        {"operation ends without sending while earlier unknown still holds",
            plan + step_b + unknown + next + "ev=plan t=x source=copy steps=0\n" +
                next + "ev=end t=x verdict=not_sent sent=0 reason=x\n", Block::Unknown},
    };

    bool ok = true;
    for (const auto& row : cases) {
        if (ParseD810Journal(row.bytes).block != row.expected) {
            std::cerr << row.name << ": journal parser changed its answer\n";
            ok = false;
        }
        if (!CheckDecision(row.name, std::string_view(row.bytes), true, row.expected)) ok = false;
    }

    const auto held = plan + step_b + mismatch;
    const auto cleared = held + reread_match;
    if (!CheckDecision("completed reread clears a mismatch", std::string_view(cleared), true, Block::None)) ok = false;
    const auto torn_reread = std::string_view(cleared).substr(0, cleared.size() - 1);
    if (!CheckDecision("unterminated reread cannot clear a mismatch", torn_reread, true, Block::Unconfirmed)) ok = false;

    // These field errors are distinct ways an operation's step can be incomplete or unreadable.
    const std::vector<std::string_view> invalid_fields{
        "i=0 alias=CAM-C item=iso code=0x500f before=0x0064 value=0x0040",
        "i=0 alias=CAM-B item=isoo code=0x500f before=0x0064 value=0x0040",
        "i=0 alias=CAM-B item=iso code=0x5007 before=0x0064 value=0x0040",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x040",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x64 value=0x0040",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x00G0",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x00C0",
        "i=0 alias=CAM-B item=iso code=0X500f before=0x0064 value=0x0040",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x00000040",
        "i=0 alias=CAM-B item=shutter_speed code=0x500d before=0x0001 value=0x00000001",
        "i=x alias=CAM-B item=iso code=0x500f before=0x0064 value=0x0040",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064",
        "i=0 alias=CAM-B item=iso code=0x500f before=0x0064 value=0x0040 extra=x",
    };
    for (const auto fields : invalid_fields) {
        const auto bytes = plan + op + "ev=step " + std::string(fields) + "\n" + match;
        if (ParseD810Journal(bytes).block != Block::Unconfirmed) {
            std::cerr << "Unreadable step fields accepted: " << fields << '\n';
            ok = false;
        }
        if (!CheckDecision(fields, std::string_view(bytes), true, Block::Unconfirmed)) ok = false;
    }
    return ok;
}
} // namespace

int main() {
    bool ok = CheckReadableJournals();
    if (!CheckDecision("absent file", std::nullopt, true, Block::None)) ok = false;
    if (!CheckDecision("unreadable location or file", std::nullopt, false, Block::Unreadable)) ok = false;
    if (!CheckDecision("unreadable location overrides bytes",
            "a0sw1 ev=reread t=x verdict=match\n", false, Block::Unreadable)) ok = false;
    if (!CheckDecision("present empty file", std::string_view{}, true, Block::Unconfirmed)) ok = false;
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
