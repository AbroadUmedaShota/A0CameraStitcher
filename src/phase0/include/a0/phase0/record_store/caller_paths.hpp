#pragma once

// The part of the capture record store that takes a path. It is for the operator window, the command line tools and the Phase 0
// evidence writer, which are given a folder by their caller. The camera agent does not include this header and does not link the
// library that holds it: the agent reaches the store through agent_records.hpp, which takes no path.
//
// The functions here are the evidence-folder guards moved out of phase0.cpp. Their bodies are unchanged except where a comment says
// otherwise, so the window and the command line tools behave exactly as before.

#include "a0/phase0/record_store/agent_records.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace a0::phase0::record_store::caller {

// True when the path is a reparse point (junction, symbolic link, ...). A path whose attributes cannot be read counts as a
// reparse point (fail-closed). A path that does not exist, or whose parent does not exist, is not one.
[[nodiscard]] bool IsReparsePoint(const std::filesystem::path& path);

// Makes `directory` (and its parents) under `trusted_root` and refuses the escape from the root (`..`, another volume) and any
// reparse point in the chain from the volume down to the directory. The chain is checked again after the folders are made.
void PrepareReparseFreeDirectory(
    const std::filesystem::path& trusted_root,
    const std::filesystem::path& directory);

// Creates `path` exclusively (CREATE_NEW), does not follow a reparse point, writes through, and flushes before closing. Throws when
// anything already exists at `path` or the parent directory is not a prepared local directory.
void WriteBytesExclusive(
    const std::filesystem::path& path,
    const std::vector<unsigned char>& bytes);

// Moves `from` to `to` without replacing: refuses when anything exists at `to`, and checks the chain of the parent of `to` from the
// volume down for a reparse point just before the move. Written through to disk.
void PublishWithoutReplace(
    const std::filesystem::path& from,
    const std::filesystem::path& to);

// Replaces every character other than [A-Za-z0-9_-] with '_'; an empty result becomes "candidate".
[[nodiscard]] std::string SanitizeFileName(std::string_view value);

// The same persistence as record_store::PersistOriginalExactlyOne, for a caller that owns the folder layout:
//   <run_root>\<transaction_id>\<camera_alias>\original.jpg(.partial)
//   <run_root>\quarantine\<transaction_id>\<camera_alias>\*.bin
// `before_atomic_rename` runs after the last check of the target and before the deadline check that precedes the rename.
// `steady_now`, when set, replaces the clock for the deadline checks (tests only).
// The folder names are not checked here: the caller supplies names it has checked itself.
[[nodiscard]] PersistOutcome PersistOriginalExactlyOne(
    const std::filesystem::path& run_root,
    std::string_view transaction_id,
    std::string_view camera_alias,
    const std::vector<Candidate>& candidates,
    std::optional<std::chrono::steady_clock::time_point> deadline,
    const std::function<void()>& before_atomic_rename,
    const std::function<std::chrono::steady_clock::time_point()>& steady_now,
    const StateCallback& on_state);

} // namespace a0::phase0::record_store::caller
