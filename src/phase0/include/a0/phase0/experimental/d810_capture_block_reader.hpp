#pragma once

// Interpret the operation journal to decide whether a pair capture is held.

#include "a0/phase0/experimental/d810_settings.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

enum class D810Camera : std::uint8_t { A = 0, B = 1 };

// --- Item table ------------------------------------------------------------------
enum class D810WriteItem : std::uint8_t { ExposureMode, IsoAuto, Iso, ShutterSpeed, Aperture, WhiteBalance, Metering, ExposureCompensation };
inline constexpr std::size_t kD810WriteItemCount = 8;
// The decision an item belongs to.
//   Adr38          the five exposure items ADR-0038 accepted.
//   Adr38Revision  white balance and metering mode: the ADR-0038 revision (the owner decided to add them).
//                  A copy plan covers them, and a product table may enable their CAM-B rows
//                  only while kD810Adr38RevisionAccepted is set.
//   Adr41          the rest (Proposed, values chosen by the operator only).
enum class D810ItemScope : std::uint8_t { Adr38, Adr38Revision, Adr41 };
// What the target body must read, in the same session and generation, before
// the item may be armed (ADR-0038 decision 4, M-3).
enum class D810WritePrecondition : std::uint8_t { LiveOff, ManualMode, ManualModeIsoAutoOff };
struct D810WriteItemSpec {
    D810WriteItem item;
    const char* name;
    D810ValueType type;
    // Candidate codes from the public sources. Items with two candidates are
    // written only at the code the fixed table confirms; the code is never
    // searched for at run time and never switched (ADR-0038 decision 13, M-7).
    std::array<std::uint16_t, 2> codes;
    std::size_t code_count;
    bool fixed;
    std::int64_t fixed_value;
    D810ItemScope scope;
    D810WritePrecondition precondition;
    // Values that depend on other content of the body (white balance Manual,
    // One-push Automatic, Color Temperature, Preset): never written and never
    // copied, and "unknown" when compared.
    std::array<std::int64_t, 4> excluded;
    std::size_t excluded_count;
    // A closed list of the values that may be written (the values whose meaning
    // is named in third_party/PTP_PROTOCOL_REFERENCES.md). Empty: no list.
    std::array<std::int64_t, 8> allowed;
    std::size_t allowed_count;
};
// Table order is the write order (ADR-0038 decision 5). Picture Control and
// Active D-Lighting are absent on purpose: their scalar type is not settled.
inline constexpr std::array<D810WriteItemSpec, kD810WriteItemCount> kD810WriteItems{{
    {D810WriteItem::ExposureMode, "exposure_mode", D810ValueType::Uint16, {0x500e, 0}, 1, true, 1, D810ItemScope::Adr38, D810WritePrecondition::LiveOff, {}, 0, {}, 0},
    {D810WriteItem::IsoAuto, "iso_auto", D810ValueType::Uint8, {0xd054, 0xd16a}, 2, true, 0, D810ItemScope::Adr38, D810WritePrecondition::ManualMode, {}, 0, {}, 0},
    {D810WriteItem::Iso, "iso", D810ValueType::Uint16, {0x500f, 0}, 1, false, 0, D810ItemScope::Adr38, D810WritePrecondition::ManualModeIsoAutoOff, {}, 0, {}, 0},
    {D810WriteItem::ShutterSpeed, "shutter_speed", D810ValueType::Uint32, {0x500d, 0xd100}, 2, false, 0, D810ItemScope::Adr38, D810WritePrecondition::ManualModeIsoAutoOff, {}, 0, {}, 0},
    {D810WriteItem::Aperture, "aperture", D810ValueType::Uint16, {0x5007, 0}, 1, false, 0, D810ItemScope::Adr38, D810WritePrecondition::ManualModeIsoAutoOff, {}, 0, {}, 0},
    // White balance: the kind only (Automatic, Daylight, Fluorescent, Tungsten, Flash, Cloudy, Shade). Manual (1),
    // One-push Automatic (3), Color Temperature (0x8012) and Preset (0x8013) lean on content held in the body
    // (a measured white, a temperature in another property), which a copy cannot carry.
    {D810WriteItem::WhiteBalance, "white_balance", D810ValueType::Uint16, {0x5005, 0}, 1, false, 0, D810ItemScope::Adr38Revision, D810WritePrecondition::ManualModeIsoAutoOff,
        {1, 3, 0x8012, 0x8013}, 4, {2, 4, 5, 6, 7, 0x8010, 0x8011}, 7},
    {D810WriteItem::Metering, "metering", D810ValueType::Uint16, {0x500b, 0}, 1, false, 0, D810ItemScope::Adr38Revision, D810WritePrecondition::ManualModeIsoAutoOff,
        {}, 0, {1, 2, 3, 4}, 4},
    {D810WriteItem::ExposureCompensation, "exposure_compensation", D810ValueType::Int16, {0x5010, 0}, 1, false, 0, D810ItemScope::Adr41, D810WritePrecondition::ManualModeIsoAutoOff, {}, 0, {}, 0},
}};
constexpr bool D810WriteItemHasCode(const D810WriteItemSpec& spec, std::uint32_t code) {
    for (std::size_t i = 0; i < spec.code_count; ++i)
        if (spec.codes[i] == code) return true;
    return false;
}

// A value an unfinished operation of the record planned for one item of one camera (the `value` of a step line).
struct D810ExpectedValue {
    D810Camera camera{};
    D810WriteItem item{};
    std::uint16_t code{};
    std::int64_t value{};
};

// Why capture is held. Unconfirmed: an operation has no end line (it may have
// sent), or a line cannot be read. Unreadable: the record cannot be read at all.
enum class D810CaptureBlock : std::uint8_t { None, Mismatch, Unknown, Unconfirmed, Unreadable };
// The enum order is the strength order (None weakest, Unreadable strongest):
// StrongerD810Block compares the values. A new value goes where its strength
// is, and the static_assert below is updated with it.
inline D810CaptureBlock StrongerD810Block(D810CaptureBlock left, D810CaptureBlock right) {
    return static_cast<std::uint8_t>(left) >= static_cast<std::uint8_t>(right) ? left : right;
}
static_assert(static_cast<int>(D810CaptureBlock::None) == 0 && static_cast<int>(D810CaptureBlock::Mismatch) == 1 &&
        static_cast<int>(D810CaptureBlock::Unknown) == 2 && static_cast<int>(D810CaptureBlock::Unconfirmed) == 3 &&
        static_cast<int>(D810CaptureBlock::Unreadable) == 4,
    "capture block strength order");
inline constexpr std::string_view kD810JournalPrefix = "a0sw1";

// --- Reading the record ---------------------------------------------------------------
inline std::vector<std::string_view> SplitD810RecordLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        auto line = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        lines.push_back(line);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    return lines;
}
inline std::vector<std::string_view> SplitD810Fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (start < line.size()) {
        const auto end = line.find(' ', start);
        fields.push_back(line.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return fields;
}
// `key=value`, nothing when the key differs or the value is empty.
inline std::optional<std::string_view> D810FieldValue(std::string_view field, std::string_view key) {
    if (field.size() <= key.size() + 1 || field.substr(0, key.size()) != key || field[key.size()] != '=') return {};
    return field.substr(key.size() + 1);
}
inline std::optional<std::uint32_t> ParseD810Decimal(std::string_view text, std::uint32_t max_value) {
    if (text.empty() || text.size() > 9) return {};
    std::uint32_t value = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return {};
        value = value * 10 + static_cast<std::uint32_t>(c - '0');
    }
    if (value > max_value) return {};
    return value;
}
// `0x` and exactly `digits` lower-case hexadecimal digits (as D810Hex writes them), nothing otherwise.
inline std::optional<std::uint64_t> ParseD810HexField(std::string_view text, std::size_t digits) {
    if (digits == 0 || digits > 8 || text.size() != 2 + digits || text[0] != '0' || text[1] != 'x') return {};
    std::uint64_t value = 0;
    for (const char c : text.substr(2)) {
        unsigned digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<unsigned>(c - 'a') + 10;
        else return {};
        value = (value << 4) | digit;
    }
    return value;
}
// The value of a field written by D810ValueField, as the body reads it (sign-extended for the signed types).
inline std::int64_t D810ValueFromField(D810ValueType type, std::uint64_t raw) {
    switch (type) {
    case D810ValueType::Int8: return static_cast<std::int8_t>(raw);
    case D810ValueType::Int16: return static_cast<std::int16_t>(raw);
    case D810ValueType::Int32: return static_cast<std::int32_t>(raw);
    default: return static_cast<std::int64_t>(raw);
    }
}
// A step line: ev=step i=<n> alias=<CAM-x> item=<name> code=0x.... before=0x... value=0x... Nothing when a field
// cannot be read: an unknown camera or item, a code the item does not have, or a value of the wrong width.
inline std::optional<D810ExpectedValue> ParseD810JournalStep(const std::vector<std::string_view>& fields) {
    if (fields.size() != 9) return {};
    const auto index = D810FieldValue(fields[3], "i");
    const auto alias = D810FieldValue(fields[4], "alias");
    const auto item = D810FieldValue(fields[5], "item");
    const auto code = D810FieldValue(fields[6], "code");
    const auto before = D810FieldValue(fields[7], "before");
    const auto value = D810FieldValue(fields[8], "value");
    if (!index || !ParseD810Decimal(*index, 1000) || !alias || !item || !code || !before || !value) return {};
    D810ExpectedValue out;
    if (*alias == "CAM-A") out.camera = D810Camera::A;
    else if (*alias == "CAM-B") out.camera = D810Camera::B;
    else return {};
    const D810WriteItemSpec* spec = nullptr;
    for (const auto& candidate : kD810WriteItems)
        if (*item == candidate.name) spec = &candidate;
    if (!spec) return {};
    const auto code_value = ParseD810HexField(*code, 4);
    if (!code_value || !D810WriteItemHasCode(*spec, static_cast<std::uint32_t>(*code_value))) return {};
    const auto digits = 2 * D810ValueBytes(spec->type);
    const auto before_value = ParseD810HexField(*before, digits);
    const auto raw = ParseD810HexField(*value, digits);
    if (!before_value || !raw) return {};
    out.item = spec->item;
    out.code = static_cast<std::uint16_t>(*code_value);
    out.value = D810ValueFromField(spec->type, *raw);
    return out;
}
struct D810JournalState {
    D810CaptureBlock block{D810CaptureBlock::None};
    std::size_t operations{};
    std::size_t malformed_lines{};
    // The history since the capture was last free of a block holds a chosen plan (a plan of values the operator
    // picked, not a copy), so that a block is released by the planned values and not by comparing the two cameras.
    bool chosen_unresolved{};
    // The last planned value of each camera and item over that history, from the step lines. Steps of an
    // operation that sent nothing (end verdict not_sent) are not in it: nothing was written for them.
    std::vector<D810ExpectedValue> expected;
    // Part of that history cannot be trusted: a line of it cannot be read, or an operation that may have sent holds
    // other step lines than its plan line announced (a step line missing, repeated, out of order, or an item twice, or
    // CAM-A before CAM-B: a plan holds neither). The planned
    // values then miss steps that may have been sent, so a release does not rest on them: it compares the two
    // cameras (the rule of a history of copies), as for a history that gave no planned value.
    bool history_damaged{};
};
// The capture block the record implies. Lines that cannot be read hold capture
// as Unconfirmed until a later reread line releases it; an operation without
// its end line does the same. A later match never releases an earlier block;
// only a reread line with verdict=match does.
//
// The history for a release: a plan line that finds no block starts it afresh (no old expectation stays for the
// next operation), a reread line with verdict=match ends it, and while a block stands every operation adds its
// planned values (a later value of the same camera and item replaces the earlier one). The record is the only
// source: nothing is kept in memory, so a restart sees the same history.
//
// history_damaged is set by a line that cannot be read, anywhere from the last start of the history (a start
// clears it, as it clears the rest of the history), and by an operation that may have sent (any end other than
// `not_sent sent=0`, or none) whose step lines are not the steps= of its plan line, numbered i=0, 1, 2 ... in order, or
// hold the same (camera, item) twice, or a CAM-A step before a CAM-B one (a plan holds neither).
inline D810JournalState ParseD810Journal(std::string_view text) {
    D810JournalState state;
    std::optional<std::string> open_op;
    bool open_chosen = false;
    std::vector<D810ExpectedValue> op_steps;
    std::optional<std::size_t> op_declared; // steps= of the open operation's plan line
    bool op_in_order = true;                // its step lines came as i=0, 1, 2 ..., CAM-B before CAM-A, no (camera, item) twice
    const auto hold = [&](D810CaptureBlock block) { state.block = StrongerD810Block(state.block, block); };
    // The open operation's planned values join the history (it may have sent), or are dropped when it sent nothing.
    const auto commit = [&] {
        if (!op_in_order || op_declared != op_steps.size()) state.history_damaged = true;
        if (open_chosen) state.chosen_unresolved = true;
        for (const auto& step : op_steps) {
            const auto same = std::find_if(state.expected.begin(), state.expected.end(),
                [&](const auto& seen) { return seen.camera == step.camera && seen.item == step.item; });
            if (same != state.expected.end()) *same = step;
            else state.expected.push_back(step);
        }
        op_steps.clear();
        open_chosen = false;
        op_declared.reset();
        op_in_order = true;
    };
    const auto drop = [&] { op_steps.clear(); open_chosen = false; op_declared.reset(); op_in_order = true; };
    const auto close_open = [&] { if (open_op) { hold(D810CaptureBlock::Unconfirmed); open_op.reset(); commit(); } };
    const auto hex16 = [](std::string_view text) {
        return text.size() == 16 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
    };
    for (const auto line : SplitD810RecordLines(text)) {
        const auto fields = SplitD810Fields(line);
        const auto malformed = [&] { ++state.malformed_lines; state.history_damaged = true; close_open(); hold(D810CaptureBlock::Unconfirmed); };
        if (fields.size() < 3 || fields[0] != kD810JournalPrefix) { malformed(); continue; }
        if (fields[1] == "ev=reread") {
            const auto verdict = fields.size() == 4 ? D810FieldValue(fields[3], "verdict") : std::nullopt;
            if (!verdict || !D810FieldValue(fields[2], "t") || (*verdict != "match" && *verdict != "mismatch")) { malformed(); continue; }
            // An operation without its end line counts as unconfirmed first, so
            // a mismatching reread leaves a mismatch, never no block.
            close_open();
            if (*verdict == "match") {
                state.block = D810CaptureBlock::None;
                state.chosen_unresolved = false;
                state.history_damaged = false;
                state.expected.clear();
            } else if (state.block != D810CaptureBlock::None) state.block = D810CaptureBlock::Mismatch;
            continue;
        }
        const auto op = D810FieldValue(fields[1], "op");
        const auto event = D810FieldValue(fields[2], "ev");
        if (!op || !hex16(*op) || !event) { malformed(); continue; }
        if (*event == "plan") {
            const auto source = fields.size() == 6 ? D810FieldValue(fields[4], "source") : std::nullopt;
            if (!source || (*source != "copy" && *source != "chosen")) { malformed(); continue; }
            close_open();
            if (state.block == D810CaptureBlock::None) {
                state.chosen_unresolved = false;
                state.history_damaged = false;
                state.expected.clear();
            }
            open_op = std::string(*op);
            open_chosen = *source == "chosen";
            op_steps.clear();
            op_in_order = true;
            op_declared.reset();
            if (const auto declared = D810FieldValue(fields[5], "steps")) {
                if (const auto count = ParseD810Decimal(*declared, 1000)) op_declared = static_cast<std::size_t>(*count);
            }
            ++state.operations;
        } else if (*event == "step" || *event == "result") {
            if (!open_op || *open_op != *op || fields.size() != (*event == "step" ? 9u : 6u)) { malformed(); continue; }
            if (*event == "step") {
                const auto step = ParseD810JournalStep(fields);
                if (!step) { malformed(); continue; }
                const auto index = ParseD810Decimal(*D810FieldValue(fields[3], "i"), 1000);
                if (!index || *index != op_steps.size()) op_in_order = false;
                // A plan has each (camera, item) once and every CAM-B step before every CAM-A step; a record that says
                // otherwise was changed after it was written, and what it hides (a CAM-B step) may have been sent.
                for (const auto& seen : op_steps) {
                    if (seen.camera == step->camera && seen.item == step->item) op_in_order = false;
                    if (seen.camera == D810Camera::A && step->camera == D810Camera::B) op_in_order = false;
                }
                op_steps.push_back(*step);
            }
        } else if (*event == "end") {
            const auto verdict = fields.size() == 7 ? D810FieldValue(fields[4], "verdict") : std::nullopt;
            const auto sent = fields.size() == 7 ? D810FieldValue(fields[5], "sent") : std::nullopt;
            const auto count = sent ? ParseD810Decimal(*sent, 1000) : std::nullopt;
            if (!open_op || *open_op != *op || !verdict || !count) { malformed(); continue; }
            open_op.reset();
            if (*verdict == "mismatch") { hold(D810CaptureBlock::Mismatch); commit(); }
            else if (*verdict == "unknown") { hold(D810CaptureBlock::Unknown); commit(); }
            else if (*verdict == "not_sent") {
                if (*count != 0) { malformed(); commit(); }
                else drop();
            } else if (*verdict == "match") commit();
            else { malformed(); commit(); }
        } else malformed();
    }
    close_open();
    return state;
}

struct D810CaptureHoldDecision {
    D810CaptureBlock block;

    [[nodiscard]] bool BlocksCapture() const { return block != D810CaptureBlock::None; }
};

// An absent record is distinct from a present record that contains no completed entries.
// The caller reports whether it could inspect the journal location and read any file found there.
[[nodiscard]] inline D810CaptureHoldDecision SettingsWriteHoldsCapture(
    std::optional<std::string_view> record, bool location_readable) {
    if (!location_readable) return {D810CaptureBlock::Unreadable};
    if (!record) return {D810CaptureBlock::None};
    if (!record->ends_with('\n')) return {D810CaptureBlock::Unconfirmed};
    return {ParseD810Journal(*record).block};
}

} // namespace a0::phase0::experimental
