#pragma once
// The product's boundaries of the recalibration desk (wpd_agent_recalibration_desk.hpp): where the job's record and the confirmation's writes
// go (wpd_agent_recalibration_sinks.hpp), where the mark and the condition are read from, and the clock, the seed, the worker's priority and
// the log. Header only. Made once by the Agent's main from the root of the capture records and the host of the still capture; nothing here is
// given a path, an environment variable or a pipe field.
//
//  settings root     TrustedSettingsRoot::ForSameKnownFolder(records), asked when a confirmation is made (so a settings folder that is not
//                    there stops only the confirmation, as a write that failed)
//  read_mark         ReadRecalibrationMarkFromFolders over AgentSettingsFolder() and the window's earlier records: the code that the window reads with
//  read_condition    ReadConditionV3InForce over AgentSettingsFolder(): the reader that the Agent's own capture and the development window use
//                    (LoadFixedPreviewSource, which is SelectFixedComposite), so a revision that they refuse is refused here as well
//  measure_grid      the mat grid reading of the library
//  lifetime          the Agent must still live for two shots, the sample and the decided composite
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_paths.hpp"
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
        return std::make_unique<WpdAgentRecalibrationConfirmSink>(
            record_store::TrustedSettingsRoot::ForSameKnownFolder(records), drawing_run, *profile, hash);
    };
    boundaries.read_mark = [hash]() -> RecalibrationMarkState {
        return ReadRecalibrationMarkFromFolders(AgentSettingsFolder(), WpdAppDataFolder() / L"wpd-pair-reviews", hash);
    };
    // The condition in force that a decided composite is made with. The reader is the one that the Agent's own capture and the window read the
    // settings with (SelectFixedComposite): it also refuses a revision whose base pose is beyond the envelope and a settings folder that holds a
    // condition file beside the revisions (two sources). What it refuses is "could not be read", as when nothing is there or the folder cannot be read.
    boundaries.read_condition = [hash]() -> std::optional<m2e::LoadedFixedCompositeConditionV3> {
        try {
            return ReadConditionV3InForce(AgentSettingsFolder(), hash);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    boundaries.settings_read_folder = AgentSettingsFolder();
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
