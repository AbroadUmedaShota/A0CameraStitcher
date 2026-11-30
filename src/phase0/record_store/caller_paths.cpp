// The path-taking functions of caller_paths.hpp. Each one calls the matching function of the store without adding a check or
// removing one.

#include "a0/phase0/record_store/caller_paths.hpp"

#include "detail/path_ops.hpp"

namespace a0::phase0::record_store::caller {

bool IsReparsePoint(const std::filesystem::path& path) {
    return detail::IsReparsePoint(path);
}

void PrepareReparseFreeDirectory(
    const std::filesystem::path& trusted_root,
    const std::filesystem::path& directory) {
    detail::PrepareReparseFreeDirectory(trusted_root, directory);
}

void WriteBytesExclusive(
    const std::filesystem::path& path,
    const std::vector<unsigned char>& bytes) {
    detail::WriteBytesExclusive(path, bytes);
}

void PublishWithoutReplace(
    const std::filesystem::path& from,
    const std::filesystem::path& to) {
    detail::PublishWithoutReplace(from, to);
}

std::string SanitizeFileName(std::string_view value) {
    return detail::SanitizeFileName(value);
}

PersistOutcome PersistOriginalExactlyOne(
    const std::filesystem::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates,
    std::optional<std::chrono::steady_clock::time_point> deadline,
    const std::function<void()>& before_atomic_rename,
    const std::function<std::chrono::steady_clock::time_point()>& steady_now,
    const StateCallback& on_state) {
    return detail::PersistOriginalExactlyOne(
        run_root, transaction_id, camera_alias, candidates, deadline,
        before_atomic_rename, steady_now, on_state);
}

} // namespace a0::phase0::record_store::caller
