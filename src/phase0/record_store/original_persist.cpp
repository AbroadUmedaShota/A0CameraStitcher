#include "detail/path_ops.hpp"

#include "a0/phase0/sha256_hex.hpp"

#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace a0::phase0::record_store::detail {

// The judgement and the writes of EvidenceWriter::PersistExactlyOne, moved here. The order of the checks, the order of the
// writes and the state names are the same. What changed: the run folder is a parameter, the state record is a callback, the
// candidates are Candidate values, and the rename goes through PublishWithoutReplace.
PersistOutcome PersistOriginalExactlyOne(
    const fs::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates,
    std::optional<std::chrono::steady_clock::time_point> transaction_deadline,
    const std::function<void()>& before_atomic_rename,
    const std::function<std::chrono::steady_clock::time_point()>& steady_now,
    const StateCallback& on_state) {
    PersistOutcome frame;
    const auto record_state = [&](std::string_view state, std::string_view note) {
        if (on_state) on_state(state, note);
    };
    const auto now = [&] {
        return steady_now ? steady_now() : std::chrono::steady_clock::now();
    };
    const auto deadline_expired = [&] {
        return transaction_deadline && now() >= *transaction_deadline;
    };
    const auto watchdog_failure = [&](const fs::path& diagnostic_path) {
        frame.path = diagnostic_path;
        frame.error_category = "transaction_watchdog";
        frame.error_detail = "capture transaction watchdog expired before canonical PC original completion";
        record_state("PcOriginalPersistWatchdogExpired", frame.error_detail);
        return frame;
    };
    if (candidates.size() != 1 || !candidates.front().Attributable() || !IsValidJpeg(candidates.front().Bytes())) {
        frame.error_category = candidates.empty() ? "no_candidate" :
            (candidates.size() > 1 ? "ambiguous_candidates" :
                (!candidates.front().Attributable() ? "late_candidate" : "invalid_jpeg"));
        const fs::path quarantine = run_root / "quarantine" /
            std::string(transaction_id) / std::string(camera_alias);
        if (!candidates.empty()) {
            PrepareReparseFreeDirectory(run_root, quarantine);
        }
        for (std::size_t index = 0; index < candidates.size(); ++index) {
            const auto& candidate = candidates[index];
            WriteBytesExclusive(quarantine / (std::to_string(index) + "_" + SanitizeFileName(candidate.SourceName()) + ".bin"), candidate.Bytes());
        }
        record_state("Quarantined", {});
        return frame;
    }
    if (deadline_expired()) {
        const fs::path quarantine = run_root / "quarantine" /
            std::string(transaction_id) / std::string(camera_alias);
        PrepareReparseFreeDirectory(run_root, quarantine);
        WriteBytesExclusive(quarantine / ("watchdog_" + SanitizeFileName(candidates.front().SourceName()) + ".bin"),
            candidates.front().Bytes());
        return watchdog_failure(quarantine);
    }
    const fs::path directory = run_root / std::string(transaction_id) / std::string(camera_alias);
    const fs::path partial = directory / "original.jpg.partial";
    const fs::path final = directory / "original.jpg";
    frame.bytes = candidates.front().Bytes().size();
    frame.sha256 = Sha256Hex(candidates.front().Bytes());
    PrepareReparseFreeDirectory(run_root, directory);
    WriteBytesExclusive(partial, candidates.front().Bytes());
    if (deadline_expired()) return watchdog_failure(partial);
    if (fs::exists(final)) throw std::runtime_error("refusing to overwrite an original JPEG");
    if (before_atomic_rename) before_atomic_rename();
    if (deadline_expired()) return watchdog_failure(partial);
    try {
        PublishWithoutReplace(partial, final);
    } catch (const std::system_error& error) {
        throw std::system_error(
            error.code(),
            "cannot atomically publish durable original JPEG");
    }
    frame.path = final;
    if (deadline_expired()) return watchdog_failure(final);
    std::error_code size_error;
    const auto persisted_size = fs::file_size(final, size_error);
    std::ifstream persisted_stream(final, std::ios::binary);
    const std::vector<unsigned char> persisted_bytes{
        std::istreambuf_iterator<char>(persisted_stream),
        std::istreambuf_iterator<char>()};
    if (size_error || persisted_stream.bad() || persisted_size != frame.bytes ||
        persisted_bytes.size() != frame.bytes || !IsValidJpeg(persisted_bytes) ||
        Sha256Hex(persisted_bytes) != frame.sha256) {
        frame.error_category = "pc_original_verification_failed";
        record_state("PcOriginalVerificationFailed", {});
        return frame;
    }
    if (deadline_expired()) return watchdog_failure(final);
    frame.success = true;
    return frame;
}

std::size_t LongestPersistPathChars(
    const fs::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates) {
    const fs::path directory = run_root / std::string(transaction_id) / std::string(camera_alias);
    const fs::path quarantine = run_root / "quarantine" /
        std::string(transaction_id) / std::string(camera_alias);
    std::size_t longest = fs::absolute(directory / "original.jpg.partial").native().size();
    for (std::size_t index = 0; index < candidates.size(); ++index) {
        const std::string sanitized = SanitizeFileName(candidates[index].SourceName());
        longest = std::max(longest, fs::absolute(
            quarantine / (std::to_string(index) + "_" + sanitized + ".bin")).native().size());
        longest = std::max(longest, fs::absolute(
            quarantine / ("watchdog_" + sanitized + ".bin")).native().size());
    }
    return longest;
}

} // namespace a0::phase0::record_store::detail
