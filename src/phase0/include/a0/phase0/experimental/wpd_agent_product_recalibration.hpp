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
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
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
// the application data folder that holds both roots.
struct ReadPlaces {
    std::filesystem::path settings;
    std::filesystem::path earlier_records;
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
        return places;
    } catch (...) {
        return std::nullopt;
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
    if (const auto places = product::ReadPlacesOf(records)) {
        boundaries.settings_read_folder = places->settings;
    } else if (log) {
        log("recalibration_connected=0 reason=settings-root");
    }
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
