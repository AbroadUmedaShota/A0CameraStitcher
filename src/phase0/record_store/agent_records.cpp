// The functions of agent_records.hpp. Each one builds its own path from a checked root, a checked run and checked names, checks the
// length of the path and the chain from the volume down, and then calls the guards that were moved out of the evidence writer.

#include "detail/path_ops.hpp"

#include <Windows.h>

#include <charconv>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {

namespace {

bool IsPlainDirectory(const fs::path& path) {
    std::error_code type_error;
    return fs::is_directory(path, type_error) && !type_error && !detail::IsReparsePoint(path);
}

constexpr std::size_t kMaximumApprovalBytes = 4096;
constexpr std::string_view kApprovalPrefix = "approval-";
constexpr std::string_view kApprovalSuffix = ".json";
constexpr std::string_view kPartialSuffix = ".partial";

struct ApprovalVersion {
    std::uint64_t number{};
    bool partial{};
};

std::string ApprovalName(std::uint64_t version) {
    return std::string(kApprovalPrefix) + std::to_string(version) + std::string(kApprovalSuffix);
}

ApprovalVersion LatestApproval(const fs::path& root, const fs::path& folder) {
    detail::RequireReparseFreeDirectory(root, folder);
    ApprovalVersion latest;
    for (const auto& entry : fs::directory_iterator(folder)) {
        const std::string name = entry.path().filename().string();
        std::string_view file = name;
        const bool partial = file.ends_with(kPartialSuffix);
        if (partial) file.remove_suffix(kPartialSuffix.size());
        if (!file.starts_with(kApprovalPrefix) || !file.ends_with(kApprovalSuffix) ||
            file.size() <= kApprovalPrefix.size() + kApprovalSuffix.size()) {
            throw RecordStoreError("capture settings approval folder contains an unknown record");
        }
        const auto digits = file.substr(kApprovalPrefix.size(),
            file.size() - kApprovalPrefix.size() - kApprovalSuffix.size());
        std::uint64_t number = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number);
        detail::CheckPathLength(entry.path());
        const DWORD attributes = GetFileAttributesW(entry.path().c_str());
        if (digits.front() == '0' || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() ||
            attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
            throw RecordStoreError("capture settings approval record is unsafe");
        }
        if (number > latest.number) latest = {number, partial};
        if (number == latest.number && partial) latest.partial = true;
    }
    return latest;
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
    case RunPart::review_fallback: return run.Path() / "review-fallback";
    case RunPart::recalibration: return run.Path() / "recalibration";
    case RunPart::recalibration_review: return run.Path() / "recalibration" / "review";
    }
    throw RecordStoreError("unknown part of a run");
}

std::string SuffixText(FileSuffix suffix) {
    switch (suffix) {
    case FileSuffix::json: return ".json";
    case FileSuffix::bin: return ".bin";
    case FileSuffix::jpg_partial: return ".jpg.partial";
    case FileSuffix::png: return ".png";
    }
    throw RecordStoreError("unknown file suffix");
}

// The name of a file in a part: .png is for the record of a calibration job (recalibration) and for no other part of a run.
std::string FileNameIn(RunPart part, const SafeName& name, FileSuffix suffix) {
    if (suffix == FileSuffix::png && part != RunPart::recalibration) {
        throw RecordStoreError("this part of a run takes no .png file");
    }
    return name.Str() + SuffixText(suffix);
}

std::optional<WIN32_FILE_ATTRIBUTE_DATA> HoldAttributes(const fs::path& path) {
    detail::CheckPathLength(path);
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return std::nullopt;
        throw RecordStoreError("capture hold record cannot be inspected");
    }
    if ((attributes.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        throw RecordStoreError("capture hold record contains a reparse point");
    }
    return attributes;
}

bool HoldFolderPresent(const fs::path& path) {
    const auto attributes = HoldAttributes(path);
    if (!attributes) return false;
    if ((attributes->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        throw RecordStoreError("capture hold folder is not a directory");
    }
    return true;
}

std::string HoldFileName(HoldFileKind kind, const std::optional<SafeName>& alias) {
    if (kind == HoldFileKind::registration && !alias) return "registration.json";
    if (alias && alias->Str().size() == 5 && alias->Str().starts_with("CAM-") &&
        alias->Str().back() >= 'A' && alias->Str().back() <= 'Z') {
        if (kind == HoldFileKind::power_cycle) return alias->Str() + ".power-cycle";
        if (kind == HoldFileKind::card_check) return alias->Str() + ".card-check";
    }
    throw RecordStoreError("capture hold record name is invalid");
}

template <typename Attributes>
std::array<std::uint64_t, 3> HoldStamp(const Attributes& attributes) {
    const auto combine = [](DWORD high, DWORD low) {
        return (static_cast<std::uint64_t>(high) << 32) | low;
    };
    return {combine(attributes.ftCreationTime.dwHighDateTime, attributes.ftCreationTime.dwLowDateTime),
        combine(attributes.ftLastWriteTime.dwHighDateTime, attributes.ftLastWriteTime.dwLowDateTime),
        combine(attributes.nFileSizeHigh, attributes.nFileSizeLow)};
}

fs::path HoldArchiveFile(const HoldEntry& entry, HoldArchiveName naming, const SafeName& suffix) {
    if (naming == HoldArchiveName::unknown_record) return "unknown-" + suffix.Str();
    if (entry.Name() == L"registration.json") return "registration." + suffix.Str() + ".json";
    auto name = entry.Name();
    // A card image was observed before its pending record was created. Archive that record under the card-check kind.
    if (name.ends_with(L".card-check.partial")) name.remove_suffix(std::wstring_view(L".partial").size());
    const auto extension = name.find(L'.');
    if (extension == std::wstring_view::npos ||
        (name.substr(extension) != L".power-cycle" && name.substr(extension) != L".card-check")) {
        throw RecordStoreError("capture hold record archive name is invalid");
    }
    const auto stem = name.substr(0, extension);
    if (stem.size() != 5 || !stem.starts_with(L"CAM-") || stem.back() < L'A' || stem.back() > L'Z') {
        throw RecordStoreError("capture hold record archive name is invalid");
    }
    fs::path archived(name);
    archived += "." + suffix.Str() + ".json";
    return archived;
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

CaptureCandidate::CaptureCandidate(const std::vector<unsigned char>& bytes, bool attributable) noexcept
    : bytes_(&bytes), attributable_(attributable) {}

const std::vector<unsigned char>& CaptureCandidate::Bytes() const noexcept { return *bytes_; }

bool CaptureCandidate::Attributable() const noexcept { return attributable_; }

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

std::optional<std::uint64_t> RecordVolumeFreeBytes(const TrustedRecordRoot& root) noexcept {
    ULARGE_INTEGER available{};
    if (!GetDiskFreeSpaceExW(root.Path().c_str(), &available, nullptr, nullptr)) return std::nullopt;
    return available.QuadPart;
}

void WriteApprovedSettingsExclusive(const TrustedRecordRoot& root, const std::vector<unsigned char>& bytes,
    std::chrono::steady_clock::time_point deadline) {
    detail::Guarded([&] {
        if (bytes.empty() || bytes.size() > kMaximumApprovalBytes)
            throw RecordStoreError("capture settings approval record has an invalid length");
        const fs::path folder = root.Path() / "approved-settings";
        const auto latest = LatestApproval(root.Path(), folder);
        if (latest.number == (std::numeric_limits<std::uint64_t>::max)())
            throw RecordStoreError("capture settings approval version limit reached");
        const fs::path file = folder / ApprovalName(latest.number + 1);
        fs::path partial = file;
        partial += kPartialSuffix;
        const auto require_time = [&] {
            if (std::chrono::steady_clock::now() >= deadline)
                throw RecordStoreError("capture settings approval deadline passed");
        };
        detail::CheckPathLength(partial);
        require_time();
        detail::WriteBytesExclusive(partial, bytes);
        detail::RequireReparseFreeChain(partial);
        require_time();
        detail::PublishWithoutReplace(partial, file);
    });
}

namespace detail {

std::optional<std::vector<unsigned char>> ReadBytesNoFollow(const fs::path& path, std::size_t max_bytes) {
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return std::nullopt;
    std::vector<unsigned char> buffer;
    BY_HANDLE_FILE_INFORMATION information{};
    DWORD read = 0;
    bool success = GetFileType(handle) == FILE_TYPE_DISK && GetFileInformationByHandle(handle, &information) &&
        (information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0 &&
        information.nFileSizeHigh == 0 && information.nFileSizeLow > 0 && information.nFileSizeLow <= max_bytes;
    if (success) {
        buffer.resize(information.nFileSizeLow);
        success = ReadFile(handle, buffer.data(), information.nFileSizeLow, &read, nullptr) != 0;
    }
    const bool closed = CloseHandle(handle) != 0;
    if (!success || !closed || read != information.nFileSizeLow) return std::nullopt;
    return buffer;
}

} // namespace detail

std::optional<std::vector<unsigned char>> ReadApprovedSettings(const TrustedRecordRoot& root) {
    return detail::Guarded([&]() -> std::optional<std::vector<unsigned char>> {
        const fs::path folder = root.Path() / "approved-settings";
        const auto latest = LatestApproval(root.Path(), folder);
        if (latest.number == 0) return std::nullopt;
        if (latest.partial) throw RecordStoreError("capture settings approval was not published");
        const fs::path file = folder / ApprovalName(latest.number);
        detail::RequireReparseFreeDirectory(root.Path(), folder);
        detail::CheckPathLength(file);
        auto bytes = detail::ReadBytesNoFollow(file, kMaximumApprovalBytes);
        if (!bytes) throw RecordStoreError("capture settings approval cannot be read");
        return bytes;
    });
}

HoldsLocation::HoldsLocation(TrustedRecordRoot root) : root_(std::move(root)) {}

HoldsLocation HoldsLocation::From(const TrustedRecordRoot& root) { return HoldsLocation(root); }

const TrustedRecordRoot& HoldsLocation::Root() const noexcept { return root_; }

HoldEntry::HoldEntry(std::wstring name, bool directory, std::array<std::uint64_t, 3> stamp)
    : name_(std::move(name)), directory_(directory), stamp_(stamp) {}

std::wstring_view HoldEntry::Name() const noexcept { return name_; }

bool HoldEntry::IsDirectory() const noexcept { return directory_; }

bool HoldEntry::operator==(const HoldEntry& other) const {
    return name_ == other.name_ && directory_ == other.directory_ && stamp_ == other.stamp_;
}

fs::path HoldEntry::CheckedPath(const HoldsLocation& holds) const {
    const auto& root = holds.Root().Path();
    const auto folder = root / "holds";
    detail::RequireReparseFreeDirectory(root, folder);
    const auto file = folder / name_;
    const auto attributes = HoldAttributes(file);
    if (!attributes || HoldEntry(name_, (attributes->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, HoldStamp(*attributes)) != *this) {
        throw RecordStoreError("capture hold record changed");
    }
    return file;
}

HoldListing HoldEntry::ListHolds(const HoldsLocation& holds) {
    return detail::Guarded([&] {
        const fs::path& root = holds.Root().Path();
        detail::RequireReparseFreeChain(root);
        const fs::path folder = root / "holds";
        const bool pairs_present = HoldFolderPresent(root / "pairs");
        const bool settings_present = HoldFolderPresent(root / "approved-settings");
        if (!HoldFolderPresent(folder)) return HoldListing{true, {}};
        const bool cleared_present = HoldFolderPresent(folder / "cleared");
        const bool released_present = HoldFolderPresent(folder / "released");
        HoldListing result{!pairs_present || !settings_present || !cleared_present || !released_present, {}};
        detail::RequireReparseFreeDirectory(root, folder);
        for (const auto& item : fs::directory_iterator(folder)) {
            const std::wstring name = item.path().filename().native();
            if (name.empty() || name.back() == L'.' || name.back() == L' ' || name.find_first_of(L"/\\:") != std::wstring::npos) {
                throw RecordStoreError("capture hold record name cannot be inspected");
            }
            const auto attributes = HoldAttributes(item.path());
            if (!attributes) throw RecordStoreError("capture hold record disappeared while listing");
            const bool directory = (attributes->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (name == L"cleared" || name == L"released") {
                if (!directory) throw RecordStoreError("capture hold archive is not a directory");
                continue;
            }
            if (CompareStringOrdinal(name.c_str(), -1, L"cleared", -1, TRUE) == CSTR_EQUAL ||
                CompareStringOrdinal(name.c_str(), -1, L"released", -1, TRUE) == CSTR_EQUAL) {
                throw RecordStoreError("capture hold archive has an unexpected name");
            }
            result.entries.push_back(HoldEntry(name, directory, HoldStamp(*attributes)));
        }
        return result;
    });
}

std::vector<unsigned char> HoldEntry::ReadHoldFile(const HoldsLocation& holds) const {
    return detail::Guarded([&] {
        if (IsDirectory()) throw RecordStoreError("capture hold record is not a file");
        const fs::path file = CheckedPath(holds);
        const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) throw RecordStoreError("capture hold record cannot be read");
        std::array<unsigned char, kMaximumHoldFileBytes> buffer{};
        BY_HANDLE_FILE_INFORMATION information{};
        DWORD read = 0;
        const bool success = GetFileInformationByHandle(handle, &information) &&
            (information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0 &&
            HoldStamp(information) == stamp_ &&
            information.nFileSizeHigh == 0 && information.nFileSizeLow <= buffer.size() &&
            ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr);
        const bool closed = CloseHandle(handle) != 0;
        if (!success || !closed || read != information.nFileSizeLow) throw RecordStoreError("capture hold record cannot be read");
        return std::vector<unsigned char>(buffer.begin(), buffer.begin() + read);
    });
}

void CreateHoldExclusive(const HoldsLocation& holds, HoldFileKind kind, const std::optional<SafeName>& alias,
    const std::vector<unsigned char>& bytes) {
    detail::Guarded([&] {
        if (bytes.size() > kMaximumHoldFileBytes) throw RecordStoreError("capture hold record is too large");
        const fs::path& root = holds.Root().Path();
        const fs::path folder = root / "holds";
        const fs::path file = folder / HoldFileName(kind, alias);
        fs::path partial = file;
        partial += ".partial";
        detail::RequireReparseFreeDirectory(root, folder);
        detail::CheckPathLength(partial);
        if (HoldAttributes(file)) throw RecordStoreError("capture hold record already exists");
        detail::WriteBytesExclusive(partial, bytes);
        detail::RequireReparseFreeChain(partial);
        detail::PublishWithoutReplace(partial, file);
    });
}

void HoldEntry::MoveHold(const HoldsLocation& holds, HoldDestination destination, HoldArchiveName naming, const SafeName& suffix) const {
    detail::Guarded([&] {
        const fs::path& root = holds.Root().Path();
        const fs::path folder = root / "holds";
        fs::path archive;
        switch (destination) {
        case HoldDestination::cleared:
            if (naming != HoldArchiveName::record || IsDirectory() || !Name().ends_with(L".power-cycle")) {
                throw RecordStoreError("only a power cycle record can be cleared after capture");
            }
            archive = folder / "cleared";
            break;
        case HoldDestination::released: archive = folder / "released"; break;
        default: throw RecordStoreError("capture hold archive is invalid");
        }
        const fs::path to = archive / HoldArchiveFile(*this, naming, suffix);
        detail::CheckPathLength(to);
        detail::RequireReparseFreeDirectory(root, archive);
        const fs::path from = CheckedPath(holds);
        detail::PublishWithoutReplace(from, to);
    });
}

void CreateHoldsFolders(const HoldsLocation& holds) {
    detail::Guarded([&] {
        const fs::path& root = holds.Root().Path();
        const fs::path folder = root / "holds";
        const std::array folders{root / "pairs", root / "approved-settings", folder / "cleared", folder / "released"};
        // Preflight the whole layout before making any missing folder.
        detail::RequireReparseFreeChain(root);
        (void)HoldFolderPresent(root);
        (void)HoldFolderPresent(folder);
        for (const auto& path : folders) {
            detail::RequireReparseFreeChain(path);
            (void)HoldFolderPresent(path);
        }
        for (const auto& path : folders) detail::PrepareReparseFreeDirectory(root, path);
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

bool CreateRunPartExclusive(const RecordRun& run, RunPart part) {
    return detail::Guarded([&] {
        const fs::path directory = PartDirectory(run, part, std::nullopt);
        detail::CheckPathLength(directory);
        detail::RequireReparseFreeDirectory(run.RootPath(), run.Path());
        try {
            // Makes exactly this folder: the parent must be there, and a folder that is there is not made again.
            detail::CreateDirectoryExclusive(run.RootPath(), directory);
        } catch (const std::system_error& error) {
            if (error.code().value() == static_cast<int>(ERROR_ALREADY_EXISTS)) return false;
            throw;
        }
        return true;
    });
}

std::optional<ReviewRevisionNumber> ReviewRevisionNumber::Check(std::uint32_t value) noexcept {
    if (value < kMinimum || value > kMaximum) return std::nullopt;
    return ReviewRevisionNumber(value);
}

std::uint32_t ReviewRevisionNumber::Value() const noexcept { return value_; }

ReviewRevisionNumber::ReviewRevisionNumber(std::uint32_t value) noexcept : value_(value) {}

fs::path RevisionReviewPath(const RecordRun& run, ReviewRevisionNumber revision) {
    // Four digits: 0002 to 0999 (the number is 999 at most).
    std::string name = "review-r";
    const std::string digits = std::to_string(revision.Value());
    name.append(4 - digits.size(), '0');
    name += digits;
    return run.Path() / name;
}

bool CreateRevisionReviewExclusive(const RecordRun& run, ReviewRevisionNumber revision) {
    return detail::Guarded([&] {
        const fs::path directory = RevisionReviewPath(run, revision);
        detail::CheckPathLength(directory);
        detail::RequireReparseFreeDirectory(run.RootPath(), run.Path());
        try {
            // Makes exactly this folder: the run folder must be there, and a folder that is there is not made again.
            detail::CreateDirectoryExclusive(run.RootPath(), directory);
        } catch (const std::system_error& error) {
            if (error.code().value() == static_cast<int>(ERROR_ALREADY_EXISTS)) return false;
            throw;
        }
        return true;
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
        const fs::path file = directory / FileNameIn(part, name, suffix);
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
        const fs::path file = directory / FileNameIn(part, name, suffix);
        detail::CheckPathLength(file);
        detail::RequireReparseFreeDirectory(run.Path(), directory);
        return detail::OpenExclusiveFile(file);
    });
}

PersistOutcome PersistOriginalExactlyOne(
    const RecordRun& run,
    const SafeName& alias,
    const std::vector<CaptureCandidate>& candidates,
    std::chrono::steady_clock::time_point deadline,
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
            std::vector<Candidate> named;
            named.reserve(candidates.size());
            for (const auto& candidate : candidates) {
                named.emplace_back("camera-original.jpg", candidate.Bytes(), candidate.Attributable());
            }
            if (detail::LongestPersistPathChars(run.Path(), transaction, alias.Str(), named) > detail::kMaxPathChars) {
                throw RecordStoreError("capture record path is too long to be written safely");
            }
            detail::RequireReparseFreeChain(run.Path());
            return detail::PersistOriginalExactlyOne(
                run.Path(), transaction, alias.Str(), named, deadline, {}, {}, guarded_callback);
        });
    } catch (const CallbackFailed&) {
        std::rethrow_exception(callback_failure);
    }
}

} // namespace a0::phase0::record_store
