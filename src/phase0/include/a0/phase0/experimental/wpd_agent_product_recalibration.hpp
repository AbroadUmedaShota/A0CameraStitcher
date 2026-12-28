#pragma once
// The product's boundaries of the recalibration desk (wpd_agent_recalibration_desk.hpp): where the job's record and the confirmation's writes
// go (wpd_agent_recalibration_sinks.hpp), where the mark and the condition are read from, and the clock, the seed, the worker's priority and
// the log. Header only. Made once by the Agent's main from the root of the capture records and the host of the still capture; nothing here is
// given a path, an environment variable or a pipe field, and nothing here asks the system for a known folder: every place of the settings
// that the desk writes or reads is the root that the store makes of the capture records root (SettingsRootOf), or the folder beside it.
//
//  settings root     SettingsRootOf(records), that is TrustedSettingsRoot::ForSameKnownFolder: the sibling phase0 of the records root,
//                    checked as the records root is checked. Made again at each use: the confirmation writes under it, and the reads below
//                    read under it, so the folder read is the folder written. A root that cannot be made stops the confirmation (a write
//                    that failed) and is read as nothing (ReadPlacesOf)
//  read_mark         ReadRecalibrationMarkFromFolders over that root and the window's earlier records beside it (wpd-pair-reviews in the
//                    folder above the root): the code that the window reads with. No root: unknown
//  read_condition    ReadConditionV3InForce over that root: the reader that the Agent's own capture and the development window use
//                    (LoadFixedPreviewSource, which is SelectFixedComposite), so a revision that they refuse is refused here as well. No root:
//                    nothing
//  job's folder      that root as it is when the boundaries are made. When it cannot be made then, the job has no folder, the desk is not
//                    connected and never opens, and the log says so once
//  measure_grid      the mat grid reading of the library
//  lifetime          the Agent must still live for two shots, the sample and the decided composite
//  placement record  (#463) the record of the placement of the two cameras is read and written under the same root that the job's folder is
//                    taken from (the one made when the boundaries are made; no other root is made for it). No root then: no record
//  provisional       (#463) the condition of a placement that is not the condition's own, made in memory with the raster and the seam
//                    that the job makes its revisions with
//  keep_hand         (#471) the keeping of a position set by hand as the calibration: the revision in force is read with the reader of
//                    read_condition, its profile from the same root, the record is made by the library (MakeHandRevision) and written by the
//                    one write of a revision of the sinks (PublishWpdAgentRevision). The root is made again at each use, as for the
//                    confirmation. No root: nothing is kept
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/hand_revision.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still_host.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include <Windows.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::experimental {

namespace wpd_agent_product_recalibration_detail {

// YYYY-MM-DDTHH:MM:SSZ, from the system clock, in UTC.
[[nodiscard]] inline std::string UtcNow() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
    if (gmtime_s(&parts, &now) != 0) throw std::runtime_error("the clock cannot be read");
    char text[32]{};
    std::snprintf(text, sizeof text, "%04d-%02d-%02dT%02d:%02d:%02dZ", parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday,
        parts.tm_hour, parts.tm_min, parts.tm_sec);
    return text;
}

[[nodiscard]] inline std::uint64_t Seed() {
    std::random_device device;
    const std::uint64_t high = device();
    const std::uint64_t low = device();
    return (high << 32) | low;
}

// Runs `body` on the calling thread one step below normal priority and puts the priority back after it, however it ends.
inline void RunBelowNormal(const std::function<void()>& body) {
    const HANDLE thread = GetCurrentThread();
    const int before = GetThreadPriority(thread);
    const bool lowered = before != THREAD_PRIORITY_ERROR_RETURN && SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL) != 0;
    struct Restore {
        HANDLE thread;
        int priority;
        bool active;
        ~Restore() {
            if (active) (void)SetThreadPriority(thread, priority);
        }
    } restore{thread, before, lowered};
    body();
}

// The root of the settings folder, from the capture records root: the store's one maker (ForSameKnownFolder), which takes the sibling phase0
// of the records root and checks it as it checks the records root. The confirmation writes under it and every read of the desk reads under
// it. Throws (RecordStoreError) when it cannot be made.
[[nodiscard]] inline record_store::TrustedSettingsRoot SettingsRootOf(const record_store::TrustedRecordRoot& records) {
    return record_store::TrustedSettingsRoot::ForSameKnownFolder(records);
}

// The places that the desk reads: the settings root itself, and the development window's earlier records, wpd-pair-reviews, beside it in
// the application data folder that holds both roots. `root` is that same root, for the record of the placement (#463).
struct ReadPlaces {
    std::filesystem::path settings;
    std::filesystem::path earlier_records;
    std::optional<record_store::TrustedSettingsRoot> root;
};

// The places to read, from the root that SettingsRootOf makes. nullopt when that root cannot be made (the settings folder is not there or is
// not a plain folder, a reparse point lies on the way, the drive is not a fixed one, the records root has no folder above it): then there is
// nothing to read, as when the files cannot be read, and no other place is read instead. Never throws.
[[nodiscard]] inline std::optional<ReadPlaces> ReadPlacesOf(const record_store::TrustedRecordRoot& records) noexcept {
    try {
        const auto root = SettingsRootOf(records);
        ReadPlaces places;
        places.settings = root.Path();
        places.earlier_records = root.Path().parent_path() / L"wpd-pair-reviews";
        places.root.emplace(root);
        return places;
    } catch (...) {
        return std::nullopt;
    }
}

// The three boundaries of the placement of the two cameras (#463). The reader and the writer work under `root` (the root of ReadPlacesOf, made
// once when the boundaries are made); without it there is no record. The writer parses its own text again before it publishes (the number in
// it is the number of the file, and the placement is one the stage supports), and writes the record's text with its one newline; it never
// replaces and never skips a number (PublishRigLayoutExclusive). It is called only by the stage 2 session's change of the placement.
[[nodiscard]] inline AgentRigLayoutParts RigLayoutPartsOf(const std::optional<record_store::TrustedSettingsRoot>& root,
    const a0::m2::experimental::FixedCompositeSha256& hash) {
    namespace m2e = a0::m2::experimental;
    AgentRigLayoutParts parts;
    if (root) {
        parts.reader = [settings = *root]() -> AgentRigLayoutFolder {
            const auto found = record_store::ReadRigLayout(settings);
            AgentRigLayoutFolder folder;
            folder.state = found.state == record_store::RigLayoutFolderState::read ? m2e::RigLayoutRecordState::read
                : found.state == record_store::RigLayoutFolderState::none        ? m2e::RigLayoutRecordState::none
                                                                                  : m2e::RigLayoutRecordState::unreadable;
            folder.bytes = found.bytes;
            folder.newest_number = found.newest_number;
            return folder;
        };
        parts.writer = [settings = *root](std::uint32_t number, const std::string& text) -> bool {
            const auto checked = record_store::RigLayoutNumber::Check(number);
            if (!checked) return false;
            try {
                const auto parsed = m2e::ParseRigLayoutRecord(text);
                if (parsed.sequence != number || !m2e::IsSupportedPlacement(parsed.placement)) return false;
                const std::string line = text + "\n";
                (void)record_store::PublishRigLayoutExclusive(settings, *checked, std::vector<unsigned char>(line.begin(), line.end()));
                return true;
            } catch (...) {
                return false;
            }
        };
    }
    parts.provisional = [hash](const m2e::LoadedFixedCompositeConditionV3& in_force, std::string_view profile_bytes,
                            const m2e::RigPlacement& placement) {
        // The view's condition: the range is decided anew when a camera is turned a quarter (#470), and is MakeProvisionalCondition's otherwise.
        return m2e::MakeProvisionalConditionForView(in_force, profile_bytes, placement, kRecalibrationRasterPlacement, kRecalibrationSeamPlacement, hash);
    };
    return parts;
}

// The keeping of a position set by hand as the calibration (#471), under `settings`. The parent is the condition in force as the capture reads
// it (ReadConditionV3InForce), and it must be the condition that the result was made with; its profile is read from the same folder and held
// to the SHA-256 that the record names. The record is the library's (MakeHandRevision: the pose bit for bit, the parent's identity, the pose
// range and the cover at the pose). The write is the one write of a revision (PublishWpdAgentRevision), which reads the revision in force once
// more and places the record only as its next one, and the revision in force is read back before "kept" is said. Never throws: what fails
// after the write was begun is write_failed with may_be_written.
[[nodiscard]] inline WpdAgentHandKeepOutcome KeepHandRevision(const record_store::TrustedSettingsRoot& settings,
    const a0::m2::experimental::FixedCompositeSha256& hash, const WpdAgentHandKeepRequest& request,
    std::chrono::system_clock::time_point created) noexcept {
    namespace m2e = a0::m2::experimental;
    WpdAgentHandKeepOutcome out;
    try {
        const auto in_force = ReadConditionV3InForce(settings.Path(), hash);
        if (!in_force) {
            out.end = WpdAgentHandKeepEnd::no_revision;
            return out;
        }
        if (request.condition_sha256.empty() || in_force->file_sha256 != request.condition_sha256) {
            out.end = WpdAgentHandKeepEnd::condition_changed;
            return out;
        }
        const auto profile = recalibration_job_detail::ReadPlainFile(settings.Path() / in_force->condition.source.profile_file,
            m2e::kMaximumFixedCompositeProfileBytes);
        if (!profile || recalibration_job_detail::Sha(hash, *profile) != in_force->condition.source.profile_file_sha256) {
            out.end = WpdAgentHandKeepEnd::profile_unreadable;
            return out;
        }
        const std::string profile_text(profile->begin(), profile->end());
        m2e::HandRevisionRequest make;
        make.parent = &*in_force;
        make.profile_bytes = profile_text;
        make.pose = request.pose;
        make.surface = request.surface;
        make.threads = request.threads;
        make.created = created;
        const auto made = m2e::MakeHandRevision(make, hash);
        out.seam_dx_px = made.entered.seam_dx_px;
        out.seam_dy_px = made.entered.seam_dy_px;
        out.rotation_deg = made.entered.rotation_deg;
        out.maximum_seam_displacement_px = made.maximum_seam_displacement_px;
        out.seen_difference_px = made.seam_difference_px;
        switch (made.refusal) {
        case m2e::HandRevisionRefusal::none: break;
        case m2e::HandRevisionRefusal::nothing_to_keep: out.end = WpdAgentHandKeepEnd::nothing_to_keep; return out;
        case m2e::HandRevisionRefusal::outside_envelope: out.end = WpdAgentHandKeepEnd::outside_range; return out;
        case m2e::HandRevisionRefusal::not_covered: out.end = WpdAgentHandKeepEnd::not_covered; return out;
        case m2e::HandRevisionRefusal::pose_not_finite:
        case m2e::HandRevisionRefusal::record_refused: out.end = WpdAgentHandKeepEnd::record_refused; return out;
        }
        if (!made.condition) {
            out.end = WpdAgentHandKeepEnd::record_refused;
            return out;
        }
        out.end = WpdAgentHandKeepEnd::write_failed;
        out.may_be_written = true;
        const std::string text = PublishWpdAgentRevision(settings, hash, *made.condition);
        out.sequence = made.condition->revision.sequence;
        out.revision_sha256 = hash(std::vector<unsigned char>(text.begin(), text.end()));
        // Read back as the capture reads it, as the confirmation of a calibration does: "kept" is said only when the revision in force now is
        // the one just written. Otherwise the end stays write_failed with may_be_written.
        const auto written = ReadConditionV3InForce(settings.Path(), hash);
        if (!written || written->file_sha256 != out.revision_sha256) return out;
        out.end = WpdAgentHandKeepEnd::kept;
        return out;
    } catch (...) {
        if (!out.may_be_written) out.end = WpdAgentHandKeepEnd::record_refused;
        return out;
    }
}

}   // namespace wpd_agent_product_recalibration_detail

[[nodiscard]] inline WpdAgentRecalibrationBoundaries MakeWpdAgentProductRecalibrationBoundaries(
    const record_store::TrustedRecordRoot& records, const WpdAgentProductStillHost& host) {
    namespace m2e = a0::m2::experimental;
    namespace product = wpd_agent_product_recalibration_detail;
    const m2e::FixedCompositeSha256 hash = m2e::FixedCompositeBytesSha256;
    const std::function<void(std::string_view)> log = host.log;
    const WpdAgentStillClock::time_point expires = host.expires;

    WpdAgentRecalibrationBoundaries boundaries;
    boundaries.job_sink = [log](const record_store::RecordRun& drawing_run) -> std::unique_ptr<RecalibrationRecordSink> {
        return std::make_unique<WpdAgentRecalibrationRecordSink>(drawing_run, log);
    };
    boundaries.confirm_sink = [records, hash](const record_store::RecordRun& drawing_run,
                                  const std::string& candidate_profile_sha256) -> std::unique_ptr<RecalibrationConfirmSink> {
        const auto profile = record_store::ProfileSha256::Check(candidate_profile_sha256);
        if (!profile) throw std::invalid_argument("the SHA-256 of the candidate's profile is not one");
        return std::make_unique<WpdAgentRecalibrationConfirmSink>(product::SettingsRootOf(records), drawing_run, *profile, hash);
    };
    boundaries.read_mark = [records, hash]() -> RecalibrationMarkState {
        const auto places = product::ReadPlacesOf(records);
        if (!places) return RecalibrationMarkState::unknown;
        return ReadRecalibrationMarkFromFolders(places->settings, places->earlier_records, hash);
    };
    // The condition in force that a decided composite is made with. The reader is the one that the Agent's own capture and the window read the
    // settings with (SelectFixedComposite): it also refuses a revision whose base pose is beyond the envelope and a settings folder that holds a
    // condition file beside the revisions (two sources). What it refuses is "could not be read", as when nothing is there or the folder cannot be read.
    boundaries.read_condition = [records, hash]() -> std::optional<m2e::LoadedFixedCompositeConditionV3> {
        const auto places = product::ReadPlacesOf(records);
        if (!places) return std::nullopt;
        return ReadConditionV3InForce(places->settings, hash);
    };
    std::optional<record_store::TrustedSettingsRoot> rig_layout_root;
    if (const auto places = product::ReadPlacesOf(records)) {
        boundaries.settings_read_folder = places->settings;
        rig_layout_root = places->root;
    } else if (log) {
        log("recalibration_connected=0 reason=settings-root");
    }
    // The placement of the two cameras (#463): under the root just made, the one the job's folder is taken from.
    boundaries.rig_layout = product::RigLayoutPartsOf(rig_layout_root, hash);
    // The keeping of a position set by hand (#471). The root is made at the press, as the confirmation's is; one that cannot be made keeps
    // nothing.
    boundaries.keep_hand = [records, hash](const WpdAgentHandKeepRequest& request) -> WpdAgentHandKeepOutcome {
        try {
            return product::KeepHandRevision(product::SettingsRootOf(records), hash, request, std::chrono::system_clock::now());
        } catch (...) {
            return WpdAgentHandKeepOutcome{};
        }
    };
    boundaries.hash = hash;
    boundaries.computation.measure_grid = m2e::recalibration::ReadMatGrid;
    boundaries.lifetime_permits = [expires]() { return expires - WpdAgentStillClock::now() > kWpdAgentRecalibrationLifetimeNeed; };
    boundaries.utc_now = []() { return product::UtcNow(); };
    boundaries.seed = []() { return product::Seed(); };
    boundaries.low_priority = [](const std::function<void()>& body) { product::RunBelowNormal(body); };
    boundaries.log = log;
    boundaries.thread_count = 0;
    return boundaries;
}

}   // namespace a0::phase0::experimental
