// The functions of agent_records.hpp. Each one builds its own path from a checked root, a checked run and checked names, checks the
// length of the path and the chain from the volume down, and then calls the guards that were moved out of the evidence writer.

#include "detail/path_ops.hpp"

#include <Windows.h>

#include <exception>
#include <stdexcept>
#include <string>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {
namespace {

bool IsPlainDirectory(const fs::path& path) {
    std::error_code type_error;
    return fs::is_directory(path, type_error) && !type_error && !detail::IsReparsePoint(path);
}

// The folder of a part of a run. capture and quarantine_capture need an alias; the other parts take none.
fs::path PartDirectory(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias) {
    const bool needs_alias = part == RunPart::capture || part == RunPart::quarantine_capture;
    if (needs_alias != alias.has_value()) {
        throw RecordStoreError(needs_alias
            ? "this part of a run needs a camera alias"
            : "this part of a run takes no camera alias");
    }
    switch (part) {
    case RunPart::transport: return run.Path() / "transport";
    case RunPart::capture: return run.Path() / "capture" / alias->Str();
    case RunPart::quarantine_capture: return run.Path() / "quarantine" / "capture" / alias->Str();
    case RunPart::state: return run.Path() / "state";
    case RunPart::review: return run.Path() / "review";
    }
    throw RecordStoreError("unknown part of a run");
}

std::string SuffixText(FileSuffix suffix) {
    switch (suffix) {
    case FileSuffix::json: return ".json";
    case FileSuffix::bin: return ".bin";
    case FileSuffix::jpg_partial: return ".jpg.partial";
    }
    throw RecordStoreError("unknown file suffix");
}

} // namespace

// The constructor and the accessor of the root are here and not next to ForKnownFolder, so that a program that uses a root made
// elsewhere does not pull in ForKnownFolder (and the two questions it asks of the system).
TrustedRecordRoot::TrustedRecordRoot(fs::path path) : path_(std::move(path)) {}

const fs::path& TrustedRecordRoot::Path() const noexcept { return path_; }

RecordRun::RecordRun(fs::path root_path, fs::path run_path)
    : root_path_(std::move(root_path)), run_path_(std::move(run_path)) {}

const fs::path& RecordRun::Path() const noexcept { return run_path_; }

const fs::path& RecordRun::RootPath() const noexcept { return root_path_; }

Candidate::Candidate(std::string_view source_name, const std::vector<unsigned char>& bytes, bool attributable) noexcept
    : source_name_(source_name), bytes_(&bytes), attributable_(attributable) {}

std::string_view Candidate::SourceName() const noexcept { return source_name_; }

const std::vector<unsigned char>& Candidate::Bytes() const noexcept { return *bytes_; }

bool Candidate::Attributable() const noexcept { return attributable_; }

// Every function below that writes or makes a folder runs inside detail::Guarded: a failure comes out as a RecordStoreError with a
// fixed text. The text of a file system error holds the path (and so the name of the user), so it is never passed on.

RecordRun RecordRun::CreateExclusive(const TrustedRecordRoot& root, const RunId& id) {
    return detail::Guarded([&] {
        const fs::path run_path = root.Path() / "pairs" / id.Str();
        detail::CheckPathLength(run_path);
        detail::CreateDirectoryExclusive(root.Path(), run_path);
        return RecordRun(root.Path(), run_path);
    });
}

RootFoldersState EnsureRootFolders(const TrustedRecordRoot& root) {
    return detail::Guarded([&] {
        const fs::path& path = root.Path();
        detail::CheckPathLength(path / "approved-settings");
        detail::RequireReparseFreeChain(path);
        std::error_code exists_error;
        const bool existed = fs::exists(path, exists_error);
        if (exists_error) throw RecordStoreError("capture record root cannot be inspected");
        RootFoldersState state;
        if (!existed) {
            detail::PrepareReparseFreeDirectory(path, path);
            detail::PrepareReparseFreeDirectory(path, path / "pairs");
            detail::PrepareReparseFreeDirectory(path, path / "approved-settings");
            state.root_created = true;
            state.pairs_present = true;
            state.approved_settings_present = true;
            return state;
        }
        if (!IsPlainDirectory(path)) throw RecordStoreError("capture record root is not a local directory");
        state.pairs_present = IsPlainDirectory(path / "pairs");
        state.approved_settings_present = IsPlainDirectory(path / "approved-settings");
        return state;
    });
}

void CreateRunPart(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias) {
    detail::Guarded([&] {
        const fs::path directory = PartDirectory(run, part, alias);
        detail::CheckPathLength(directory);
        detail::RequireReparseFreeDirectory(run.RootPath(), run.Path());
        detail::PrepareReparseFreeDirectory(run.Path(), directory);
    });
}

void WriteRunFileExclusive(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias,
    const SafeName& name,
    FileSuffix suffix,
    const std::vector<unsigned char>& bytes) {
    detail::Guarded([&] {
        const fs::path directory = PartDirectory(run, part, alias);
        const fs::path file = directory / (name.Str() + SuffixText(suffix));
        detail::CheckPathLength(file);
        detail::RequireReparseFreeDirectory(run.Path(), directory);
        detail::WriteBytesExclusive(file, bytes);
    });
}

std::unique_ptr<ExclusiveStream> OpenExclusiveStream(
    const RecordRun& run,
    RunPart part,
    const std::optional<SafeName>& alias,
    const SafeName& name,
    FileSuffix suffix) {
    return detail::Guarded([&] {
        const fs::path directory = PartDirectory(run, part, alias);
        const fs::path file = directory / (name.Str() + SuffixText(suffix));
        detail::CheckPathLength(file);
        detail::RequireReparseFreeDirectory(run.Path(), directory);
        return detail::OpenExclusiveFile(file);
    });
}

PersistOutcome PersistOriginalExactlyOne(
    const RecordRun& run,
    const SafeName& alias,
    const std::vector<Candidate>& candidates,
    std::optional<std::chrono::steady_clock::time_point> deadline,
    const StateCallback& on_state) {
    // The caller's state callback is not part of the store: what it throws must come out as it was thrown, not as a failure of the
    // place. The callback is called through a wrapper that keeps the exception, stops the work with a marker that Guarded does not
    // catch (it is not a runtime error), and the exception is thrown again from outside Guarded.
    struct CallbackFailed {};
    std::exception_ptr callback_failure;
    const StateCallback guarded_callback = on_state
        ? StateCallback([&](std::string_view state, std::string_view note) {
              try {
                  on_state(state, note);
              } catch (...) {
                  callback_failure = std::current_exception();
                  throw CallbackFailed{};
              }
          })
        : StateCallback{};
    try {
        return detail::Guarded([&] {
            constexpr std::string_view transaction = "capture";
            if (detail::LongestPersistPathChars(run.Path(), transaction, alias.Str(), candidates) > detail::kMaxPathChars) {
                throw RecordStoreError("capture record path is too long to be written safely");
            }
            detail::RequireReparseFreeChain(run.Path());
            return detail::PersistOriginalExactlyOne(
                run.Path(), transaction, alias.Str(), candidates, deadline, {}, {}, guarded_callback);
        });
    } catch (const CallbackFailed&) {
        std::rethrow_exception(callback_failure);
    }
}

} // namespace a0::phase0::record_store