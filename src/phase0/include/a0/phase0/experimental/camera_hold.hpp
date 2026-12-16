#pragma once

#include "a0/common/protocol_json.hpp"
#include "a0/phase0/experimental/capture_hold_signals.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_protocol.hpp"
#include "a0/phase0/record_store/agent_records.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

enum class CameraHoldKind { power_cycle, card_check, records_missing, registration_changed, unknown_record };
enum class CameraHoldCause { in_flight, import_incomplete, shutter_uncertain, object_after_failure,
    object_at_preflight, card_image, record_unreadable };
enum class CameraHoldRecovery { power_cycle, card_check, power_cycle_and_card_check };

struct CameraHold {
    std::optional<std::string> alias;
    CameraHoldKind kind;
    std::optional<CameraHoldCause> cause;
    std::int32_t hold_serial{};
    CameraHoldRecovery recovery{CameraHoldRecovery::power_cycle};
};

struct CameraHolds {
    bool holds_readable{};
    std::vector<CameraHold> holds;
};

namespace camera_hold_detail {

namespace records = record_store;
namespace json = a0::common::protocol_json;

inline constexpr std::string_view kHoldSchema = "a0.camera-agent.wpd-capture-hold.v1";
inline constexpr std::string_view kRegistrationSchema = "a0.camera-agent.wpd-capture-hold-registration.v1";

struct InvalidRecord {
    [[noreturn]] static void Fail(std::string_view, std::string_view) { throw InvalidRecord{}; }
};

[[nodiscard]] inline records::SafeName Name(std::string_view text) {
    auto name = records::SafeName::Check(text);
    if (!name) throw records::RecordStoreError("capture hold record name is invalid");
    return *name;
}

[[nodiscard]] inline bool IsMapHash(std::string_view hash) {
    return hash.size() == 64 && std::all_of(hash.begin(), hash.end(), [](char value) {
        return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
    });
}

[[nodiscard]] inline std::string_view KindName(CameraHoldKind kind) {
    return kind == CameraHoldKind::power_cycle ? "powerCycle" : "cardCheck";
}

[[nodiscard]] inline std::vector<unsigned char> Bytes(std::string_view text) {
    return {text.begin(), text.end()};
}

[[nodiscard]] inline std::vector<unsigned char> RegistrationBytes(std::string_view hash) {
    return Bytes("{\"schemaVersion\":\"" + std::string(kRegistrationSchema) + "\",\"mapSha256\":\"" + std::string(hash) + "\"}");
}

[[nodiscard]] inline std::vector<unsigned char> HoldBytes(std::string_view alias, CameraHoldKind kind, std::int32_t serial) {
    return Bytes("{\"schemaVersion\":\"" + std::string(kHoldSchema) + "\",\"alias\":\"" + std::string(alias) +
        "\",\"kind\":\"" + std::string(KindName(kind)) + "\",\"reason\":\"" +
        (kind == CameraHoldKind::power_cycle ? "inFlight" : "cardImage") + "\",\"holdSerial\":" + std::to_string(serial) + "}");
}

[[nodiscard]] inline json::JsonValue ReadObject(const records::HoldsLocation& location,
    const records::HoldEntry& entry, std::size_t fields) {
    const auto bytes = entry.ReadHoldFile(location);
    const std::string text(bytes.begin(), bytes.end());
    auto object = json::BasicJsonParser<InvalidRecord, records::kMaximumHoldFileBytes>(text).Parse();
    if (object.kind != json::JsonKind::object || object.object.size() != fields) throw InvalidRecord{};
    return object;
}

[[nodiscard]] inline const std::string& ReadField(const json::JsonValue& object, const char* name,
    json::JsonKind kind = json::JsonKind::string) {
    const auto field = object.object.find(name);
    if (field == object.object.end() || field->second.kind != kind) throw InvalidRecord{};
    return field->second.string;
}

[[nodiscard]] inline bool RegistrationMatches(const records::HoldsLocation& location,
    const std::optional<records::HoldEntry>& entry, std::string_view hash) {
    if (!entry) return false;
    try {
        const auto object = ReadObject(location, *entry, 2);
        return ReadField(object, "schemaVersion") == kRegistrationSchema && ReadField(object, "mapSha256") == hash;
    } catch (const InvalidRecord&) {
        return false;
    } catch (const records::RecordStoreError&) {
        return false;
    }
}

[[nodiscard]] inline std::int32_t RecordedSerial(const records::HoldsLocation& location,
    const records::HoldEntry& entry, std::string_view alias, CameraHoldKind kind) {
    try {
        const auto object = ReadObject(location, entry, 5);
        if (ReadField(object, "schemaVersion") != kHoldSchema || ReadField(object, "alias") != alias ||
            ReadField(object, "kind") != KindName(kind)) return 0;
        const auto& reason = ReadField(object, "reason");
        if (reason != (kind == CameraHoldKind::power_cycle ? "inFlight" : "cardImage")) return 0;
        const auto& number = ReadField(object, "holdSerial", json::JsonKind::number);
        std::int32_t serial = 0;
        const auto read = std::from_chars(number.data(), number.data() + number.size(), serial);
        return read.ec == std::errc{} && read.ptr == number.data() + number.size() && serial > 0 ? serial : 0;
    } catch (const InvalidRecord&) {
        return 0;
    } catch (const records::RecordStoreError&) {
        return 0;
    }
}

struct NamedEntry {
    records::HoldEntry entry;
    std::string alias;
    CameraHoldKind kind;
    bool pending{};
    std::int32_t recorded_serial{};
};

[[nodiscard]] inline std::optional<NamedEntry> AsCameraEntry(const records::HoldEntry& entry) {
    const auto name = entry.Name();
    constexpr std::size_t alias_size = 5;
    if (name.size() <= alias_size || name.substr(0, 4) != L"CAM-" || name[4] < L'A' || name[4] > L'Z') return {};
    const auto extension = name.substr(alias_size);
    const bool pending_card = extension == L".card-check.partial";
    if (extension != L".power-cycle" && extension != L".card-check" && !pending_card) return {};
    return NamedEntry{entry, std::string("CAM-") + static_cast<char>(name[4]),
        extension == L".power-cycle" ? CameraHoldKind::power_cycle : CameraHoldKind::card_check, pending_card};
}

struct ObservedHold {
    CameraHold row;
    std::vector<records::HoldEntry> observed;
    std::int32_t recorded_serial{};

    [[nodiscard]] bool SameAs(const ObservedHold& previous) const {
        return row.alias == previous.row.alias && row.kind == previous.row.kind && row.recovery == previous.row.recovery &&
            observed == previous.observed && recorded_serial == previous.recorded_serial;
    }
};

struct Snapshot {
    bool readable{};
    std::optional<records::HoldEntry> registration;
    bool registration_matches{};
    std::vector<NamedEntry> entries;
    std::vector<ObservedHold> rows;
    std::vector<records::HoldEntry> active_entries;
};

[[nodiscard]] inline Snapshot ReadSnapshot(const records::HoldsLocation& location,
    const std::vector<std::string>& registered_aliases, std::string_view map_sha256) {
    if (!IsValidWpdAgentAliasList(registered_aliases) || !IsMapHash(map_sha256)) return {};
    records::HoldListing listing;
    try {
        listing = records::HoldEntry::ListHolds(location);
    } catch (const records::RecordStoreError&) {
        return {};
    }
    Snapshot result;
    result.readable = true;
    if (listing.records_missing) {
        result.rows.push_back({{std::nullopt, CameraHoldKind::records_missing, std::nullopt}, {}, 0});
        return result;
    }
    std::ranges::sort(listing.entries, {}, &records::HoldEntry::Name);
    result.active_entries = listing.entries;
    std::vector<records::HoldEntry> unknown_entries;
    bool unknown_includes_camera_hold = false;
    for (const auto& entry : listing.entries) {
        if (entry.Name() == L"registration.json") {
            result.registration = entry;
        } else if (auto named = AsCameraEntry(entry)) {
            if (!named->pending) named->recorded_serial = RecordedSerial(location, entry, named->alias, named->kind);
            result.entries.push_back(*named);
            if (std::ranges::find(registered_aliases, named->alias) == registered_aliases.end()) {
                unknown_entries.push_back(entry);
                unknown_includes_camera_hold = true;
            }
        } else {
            unknown_entries.push_back(entry);
        }
    }
    result.registration_matches = RegistrationMatches(location, result.registration, map_sha256);
    if (!result.entries.empty() && !result.registration_matches) {
        result.rows.push_back({{std::nullopt, CameraHoldKind::registration_changed, std::nullopt, 0,
            CameraHoldRecovery::power_cycle_and_card_check}, listing.entries, 0});
        return result;
    }
    if (!unknown_entries.empty()) {
        const auto recovery = unknown_includes_camera_hold ? CameraHoldRecovery::power_cycle_and_card_check : CameraHoldRecovery::power_cycle;
        result.rows.push_back({{std::nullopt, CameraHoldKind::unknown_record, std::nullopt, 0, recovery}, std::move(unknown_entries), 0});
    }
    for (const auto& alias : registered_aliases) {
        for (const auto kind : {CameraHoldKind::power_cycle, CameraHoldKind::card_check}) {
            const auto recovery = kind == CameraHoldKind::power_cycle ? CameraHoldRecovery::power_cycle_and_card_check
                : CameraHoldRecovery::card_check;
            ObservedHold row{{alias, kind, CameraHoldCause::record_unreadable, 0, recovery}, {}, 0};
            for (const auto& entry : result.entries) {
                if (entry.alias != alias || entry.kind != kind) continue;
                row.observed.push_back(entry.entry);
                if (entry.recorded_serial > 0) row.recorded_serial = entry.recorded_serial;
            }
            if (row.observed.empty()) continue;
            if (row.recorded_serial > 0) {
                row.row.cause = kind == CameraHoldKind::card_check ? CameraHoldCause::card_image : CameraHoldCause::in_flight;
            }
            result.rows.push_back(std::move(row));
        }
    }
    return result;
}

struct SessionAccess;

} // namespace camera_hold_detail

// One owner per Agent process. The caller serializes operations with its camera-session lock and lease.
class CameraHoldSession final {
public:
    CameraHoldSession() = default;
    CameraHoldSession(const CameraHoldSession&) = delete;
    CameraHoldSession& operator=(const CameraHoldSession&) = delete;

private:
    std::mt19937 random_{std::random_device{}()};
    std::set<std::int32_t> issued_;
    std::vector<camera_hold_detail::ObservedHold> last_rows_;
    std::map<std::int32_t, CameraHoldCause> capture_causes_;
    std::map<std::string, camera_hold_detail::NamedEntry> confirmed_power_marks_;
    std::string observed_map_;
    std::uint64_t archive_sequence_{static_cast<std::uint64_t>(random_()) << 31};
    friend struct camera_hold_detail::SessionAccess;
};

namespace camera_hold_detail {

struct SessionAccess {
    [[nodiscard]] static std::int32_t NewSerial(CameraHoldSession& session) {
        std::uniform_int_distribution<std::int32_t> next(1, (std::numeric_limits<std::int32_t>::max)());
        for (;;) {
            const auto serial = next(session.random_);
            if (session.issued_.insert(serial).second) return serial;
        }
    }

    [[nodiscard]] static std::string NextArchiveSequence(CameraHoldSession& session) {
        return std::to_string(++session.archive_sequence_);
    }

    static void RememberCause(CameraHoldSession& session, std::int32_t serial, CameraHoldCause cause) {
        session.capture_causes_.insert_or_assign(serial, cause);
    }

    static void RememberConfirmedOutcome(CameraHoldSession& session, const NamedEntry& mark) {
        session.confirmed_power_marks_.insert_or_assign(mark.alias, mark);
    }

    [[nodiscard]] static Snapshot Refresh(CameraHoldSession& session, const records::HoldsLocation& location,
        const std::vector<std::string>& aliases, std::string_view map_sha256) {
        auto snapshot = ReadSnapshot(location, aliases, map_sha256);
        if (session.observed_map_ != map_sha256) {
            session.last_rows_.clear();
            session.capture_causes_.clear();
            session.confirmed_power_marks_.clear();
            session.observed_map_ = map_sha256;
        }
        for (auto& row : snapshot.rows) {
            if (row.row.kind == CameraHoldKind::power_cycle && row.row.alias && row.recorded_serial > 0) {
                const auto confirmed = session.confirmed_power_marks_.find(*row.row.alias);
                if (confirmed != session.confirmed_power_marks_.end() && confirmed->second.recorded_serial == row.recorded_serial &&
                    confirmed->second.entry == row.observed.front()) {
                    row.row.recovery = CameraHoldRecovery::power_cycle;
                }
            }
            const auto previous = std::ranges::find_if(session.last_rows_, [&](const auto& old) { return row.SameAs(old); });
            row.row.hold_serial = previous == session.last_rows_.end() ? NewSerial(session) : previous->row.hold_serial;
            const auto cause = session.capture_causes_.find(row.recorded_serial);
            if (cause != session.capture_causes_.end()) row.row.cause = cause->second;
        }
        session.last_rows_ = snapshot.rows;
        return snapshot;
    }
};

} // namespace camera_hold_detail

[[nodiscard]] inline CameraHolds ReadCameraHolds(CameraHoldSession& session, const record_store::HoldsLocation& location,
    const std::vector<std::string>& registered_aliases, std::string_view map_sha256) {
    auto snapshot = camera_hold_detail::SessionAccess::Refresh(session, location, registered_aliases, map_sha256);
    CameraHolds result{snapshot.readable, {}};
    for (auto& row : snapshot.rows) result.holds.push_back(std::move(row.row));
    return result;
}

enum class HeldPairCaptureResult { completed, camera_hold, hold_record_unreadable, record_unwritable, hold_finalization_failed };

// The core returns one set of facts for each registered body. The caller retains the rest of the capture result.
using HeldPairCaptureCore = std::function<std::vector<CaptureHoldSignals>()>;

struct HoldClearedEvent {
    static constexpr std::string_view code = "holdCleared";
    std::string_view alias;
    std::int32_t serial;
};

using HoldClearedCallback = std::function<void(const HoldClearedEvent&)>;

namespace camera_hold_detail {

[[nodiscard]] inline CameraHoldCause RetainedCause(const CaptureHoldSignals& facts) {
    if (facts.authorized_import_incomplete) return CameraHoldCause::import_incomplete;
    if (facts.shutter_uncertain) return CameraHoldCause::shutter_uncertain;
    if (facts.object_after_failure || facts.additional_unattributed_object) return CameraHoldCause::object_after_failure;
    if (facts.object_at_preflight) return CameraHoldCause::object_at_preflight;
    return CameraHoldCause::in_flight;
}

inline void WriteRegistration(CameraHoldSession& session, const records::HoldsLocation& location,
    const std::optional<records::HoldEntry>& old, std::string_view map_sha256) {
    if (old) {
        old->MoveHold(location, records::HoldDestination::released, records::HoldArchiveName::record,
            Name(SessionAccess::NextArchiveSequence(session)));
    }
    records::CreateHoldExclusive(location, records::HoldFileKind::registration, std::nullopt, RegistrationBytes(map_sha256));
}

[[nodiscard]] inline bool OutcomeConfirmed(const CaptureHoldSignals& facts) {
    return facts.notification_read_complete && (facts.shutter_not_sent != facts.original_published_and_verified) &&
        !facts.authorized_import_incomplete && !facts.shutter_uncertain && !facts.object_after_failure &&
        !facts.additional_unattributed_object;
}

[[nodiscard]] inline bool CanClear(const CaptureHoldSignals& facts, CameraHoldCause cause) {
    return cause == CameraHoldCause::in_flight && !facts.card_image && OutcomeConfirmed(facts);
}

} // namespace camera_hold_detail

// Call after reserving the run and before any camera command. Both callers use the same record layout. A failure after
// the core runs leaves the capture result with the caller. Read the persistent holds again before deciding what may run next.
// `marked_aliases` names the bodies that get a mark and a fact set: a subset of `registered_aliases` (#460). Without it every registered
// body does. What is read is always every registered body: a hold on any of them stops the capture, and a body that was not marked gets no
// mark written, moved or cleared here, so a record that is already there stays as it was. The core returns one set of facts for each
// marked body.
[[nodiscard]] inline HeldPairCaptureResult RunHeldPairCapture(CameraHoldSession& session,
    const record_store::HoldsLocation& location, const std::vector<std::string>& registered_aliases,
    std::string_view map_sha256, const HeldPairCaptureCore& core, const HoldClearedCallback& on_cleared = {},
    const std::optional<std::vector<std::string>>& marked_aliases = std::nullopt) {
    using namespace camera_hold_detail;
    auto snapshot = SessionAccess::Refresh(session, location, registered_aliases, map_sha256);
    if (!snapshot.readable) return HeldPairCaptureResult::hold_record_unreadable;
    if (!snapshot.rows.empty()) return HeldPairCaptureResult::camera_hold;

    const std::vector<std::string>& to_mark = marked_aliases ? *marked_aliases : registered_aliases;
    if (marked_aliases) {
        // Nothing has been written yet. A list that is empty, repeats a body or names one that is not registered is refused whole.
        const std::set<std::string> distinct(to_mark.begin(), to_mark.end());
        if (to_mark.empty() || distinct.size() != to_mark.size() || !std::ranges::all_of(to_mark, [&](const std::string& alias) {
                return std::ranges::find(registered_aliases, alias) != registered_aliases.end();
            }))
            return HeldPairCaptureResult::record_unwritable;
    }

    std::map<std::string, std::int32_t> marks;
    try {
        if (!snapshot.registration_matches) WriteRegistration(session, location, snapshot.registration, map_sha256);
        for (const auto& alias : to_mark) {
            const auto serial = SessionAccess::NewSerial(session);
            records::CreateHoldExclusive(location, records::HoldFileKind::power_cycle, Name(alias),
                HoldBytes(alias, CameraHoldKind::power_cycle, serial));
            marks.emplace(alias, serial);
        }
    } catch (const records::RecordStoreError&) {
        return HeldPairCaptureResult::record_unwritable;
    }

    const auto facts = core();
    snapshot = ReadSnapshot(location, registered_aliases, map_sha256);
    if (!snapshot.readable || !snapshot.registration_matches || facts.size() != marks.size() ||
        snapshot.rows.size() != marks.size() || snapshot.entries.size() != marks.size()) {
        return HeldPairCaptureResult::hold_finalization_failed;
    }
    std::map<std::string, const CaptureHoldSignals*> by_alias;
    for (const auto& body : facts) {
        if (!marks.contains(body.alias) || !by_alias.emplace(body.alias, &body).second) {
            return HeldPairCaptureResult::hold_finalization_failed;
        }
    }
    for (const auto& entry : snapshot.entries) {
        const auto mark = marks.find(entry.alias);
        if (entry.kind != CameraHoldKind::power_cycle || mark == marks.end() || entry.recorded_serial != mark->second) {
            return HeldPairCaptureResult::hold_finalization_failed;
        }
    }

    bool finalization_failed = false;
    // Record all observed card images before any clear callback could interrupt finalization.
    for (const auto& entry : snapshot.entries) {
        const auto& body = *by_alias.at(entry.alias);
        SessionAccess::RememberCause(session, entry.recorded_serial, RetainedCause(body));
        if (body.card_image) {
            try {
                const auto serial = SessionAccess::NewSerial(session);
                records::CreateHoldExclusive(location, records::HoldFileKind::card_check, Name(entry.alias),
                    HoldBytes(entry.alias, CameraHoldKind::card_check, serial));
            } catch (const records::RecordStoreError&) {
                finalization_failed = true;
                continue;
            }
        }
        if (OutcomeConfirmed(body)) SessionAccess::RememberConfirmedOutcome(session, entry);
    }
    if (finalization_failed) return HeldPairCaptureResult::hold_finalization_failed;

    for (const auto& entry : snapshot.entries) {
        const auto& body = *by_alias.at(entry.alias);
        if (!CanClear(body, RetainedCause(body))) continue;
        try {
            entry.entry.MoveHold(location, records::HoldDestination::cleared, records::HoldArchiveName::record,
                Name(std::to_string(entry.recorded_serial)));
        } catch (const records::RecordStoreError&) {
            finalization_failed = true;
            continue;
        }
        if (on_cleared) on_cleared({entry.alias, entry.recorded_serial});
    }
    return finalization_failed ? HeldPairCaptureResult::hold_finalization_failed : HeldPairCaptureResult::completed;
}

enum class ReleaseCameraHoldResult { released, hold_changed, hold_not_found, hold_move_failed,
    live_running, capture_running, hold_record_unreadable };

namespace camera_hold_detail {

inline void ArchiveReleasedRecord(CameraHoldSession& session, const records::HoldsLocation& location,
    const records::HoldEntry& entry, std::int32_t recorded_serial) {
    const std::string suffix = recorded_serial != 0 ? std::to_string(recorded_serial)
        : "unreadable-" + SessionAccess::NextArchiveSequence(session);
    entry.MoveHold(location, records::HoldDestination::released, records::HoldArchiveName::record, Name(suffix));
}

} // namespace camera_hold_detail

// Only the operator preparation screen calls this. The owner of the session must first confirm that the relevant
// sessions (all sessions for a group hold) are closed and that no capture is in progress.
// The recovery confirmation must come from the operator accepting the displayed requirements for this serial and every
// body that the release covers. A group operation that archives camera marks also covers the bodies of those marks.
[[nodiscard]] inline ReleaseCameraHoldResult ReleaseCameraHold(CameraHoldSession& session,
    const record_store::HoldsLocation& location, const std::vector<std::string>& registered_aliases,
    std::string_view map_sha256, std::int32_t seen_hold_serial, bool capture_running, bool sessions_closed,
    std::optional<CameraHoldRecovery> confirmed_recovery) {
    using namespace camera_hold_detail;
    if (capture_running) return ReleaseCameraHoldResult::capture_running;
    if (!sessions_closed) return ReleaseCameraHoldResult::live_running;
    const auto snapshot = SessionAccess::Refresh(session, location, registered_aliases, map_sha256);
    if (!snapshot.readable) return ReleaseCameraHoldResult::hold_record_unreadable;
    if (seen_hold_serial <= 0) return ReleaseCameraHoldResult::hold_changed;
    if (snapshot.rows.empty()) return ReleaseCameraHoldResult::hold_not_found;
    const auto found = std::ranges::find_if(snapshot.rows, [&](const ObservedHold& row) {
        return row.row.hold_serial == seen_hold_serial;
    });
    if (found == snapshot.rows.end() || confirmed_recovery != found->row.recovery) return ReleaseCameraHoldResult::hold_changed;

    const auto kind = found->row.kind;
    try {
        switch (kind) {
        case CameraHoldKind::records_missing:
            records::CreateHoldsFolders(location);
            break;
        case CameraHoldKind::registration_changed:
            for (const auto& entry : snapshot.entries) {
                ArchiveReleasedRecord(session, location, entry.entry, entry.recorded_serial);
            }
            WriteRegistration(session, location, snapshot.registration, map_sha256);
            break;
        case CameraHoldKind::unknown_record:
            for (const auto& entry : found->observed) {
                entry.MoveHold(location, records::HoldDestination::released, records::HoldArchiveName::unknown_record,
                    Name(SessionAccess::NextArchiveSequence(session)));
            }
            break;
        case CameraHoldKind::power_cycle:
        case CameraHoldKind::card_check:
            for (const auto& entry : found->observed) {
                const auto serial = entry.Name().ends_with(L".partial") ? 0 : found->recorded_serial;
                ArchiveReleasedRecord(session, location, entry, serial);
            }
            break;
        }
    } catch (const records::RecordStoreError&) {
        return ReleaseCameraHoldResult::hold_move_failed;
    }

    const auto after = SessionAccess::Refresh(session, location, registered_aliases, map_sha256);
    const bool remains = std::ranges::any_of(after.rows, [&](const ObservedHold& row) {
        return row.row.kind == kind && row.row.alias == found->row.alias;
    });
    const bool archived_entries_reappear = (kind == CameraHoldKind::power_cycle || kind == CameraHoldKind::card_check ||
        kind == CameraHoldKind::unknown_record) && std::ranges::any_of(after.active_entries, [&](const auto& entry) {
            return std::ranges::any_of(found->observed, [&](const auto& old) { return entry.Name() == old.Name(); });
        });
    const bool layout_still_missing = kind != CameraHoldKind::records_missing &&
        !after.rows.empty() && after.rows.front().row.kind == CameraHoldKind::records_missing;
    return after.readable && !remains && !archived_entries_reappear && !layout_still_missing &&
        (kind != CameraHoldKind::registration_changed || (after.registration_matches && after.entries.empty()))
        ? ReleaseCameraHoldResult::released : ReleaseCameraHoldResult::hold_move_failed;
}

} // namespace a0::phase0::experimental
