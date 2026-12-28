// The diagnostic file of the camera agent (agent_records.hpp, "Diagnostic lines").
//
// Nothing in this file takes a path from a caller: the folder is made from the checked capture records root, the names are made here,
// and a line is written only when IsKeptDiagnosticLine accepts it. The file is made and written through the store's own exclusive stream
// (detail::OpenExclusiveFile: created new, never through a link, written through to the disk), so a line that has been written is on
// the disk even when the process ends at once. Another process may open the file for reading only, while it is written, so that the
// lines can be followed while the agent runs (it cannot open it for writing, delete it or move it). Every line goes to the file in one
// write call as soon as it is accepted, with no buffer of this file's own, so a reader sees it at once. Nothing in this file removes,
// replaces, moves, truncates or overwrites a file: when the
// folder already holds the most files that it may hold, no new file is made and the lines are dropped and counted. Every function that
// the camera agent calls is noexcept.

#include "detail/path_ops.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <deque>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace fs = std::filesystem;

namespace a0::phase0::record_store {

namespace {

constexpr std::size_t kMaximumWords = 16;
constexpr std::size_t kMaximumWordChars = 40;
constexpr std::size_t kMaximumNumberDigits = 6;
constexpr std::size_t kMaximumResultCodeDigits = 8;
constexpr std::size_t kMaximumNoticeCodeDigits = 4;
constexpr const char* kFolderName = "diagnostics";
constexpr std::string_view kFilePrefix = "diag-";
constexpr std::string_view kFileSuffix = ".log";
constexpr std::size_t kMinimumFileBytes = 256;
constexpr std::chrono::milliseconds kLongestRetryAfter{60000};
constexpr std::chrono::seconds kNoteInterval{5};
constexpr unsigned kNameAttempts = 8;
// diag-<13 digits>-<10 digits>.log
constexpr std::size_t kLongestNameChars = 5 + 13 + 1 + 10 + 4;
static_assert(1 + sizeof("diagnostics") - 1 + 1 + kLongestNameChars <= detail::kLongestRelativeChars,
    "the diagnostic file is within the longest relative path that the root check leaves room for");

// ---------------------------------------------------------------------------------------------------------------------------
// The shape of a line.

constexpr bool IsLowerLetter(char character) noexcept { return character >= 'a' && character <= 'z'; }
constexpr bool IsLetter(char character) noexcept { return IsLowerLetter(character) || (character >= 'A' && character <= 'Z'); }
constexpr bool IsDigit(char character) noexcept { return character >= '0' && character <= '9'; }
constexpr bool IsLowerHexDigit(char character) noexcept { return IsDigit(character) || (character >= 'a' && character <= 'f'); }

// Lower case letters, '_' and '-', no digit; not a run of eight or more letters of a to f (it would look like a hexadecimal tag); not a word
// that starts with "cam-" (a camera is named only by the aliases CAM-A to CAM-D, never by a lower case form of them).
bool IsWordText(std::string_view text) noexcept {
    if (text.empty() || text.size() > kMaximumWordChars) return false;
    if (!IsLowerLetter(text.front()) || !IsLowerLetter(text.back()) || text.starts_with("cam-")) return false;
    bool only_hexadecimal_letters = true;
    for (const char character : text) {
        if (!IsLowerLetter(character) && character != '_' && character != '-') return false;
        if (character < 'a' || character > 'f') only_hexadecimal_letters = false;
    }
    return !(text.size() >= 8 && only_hexadecimal_letters);
}

bool IsAliasText(std::string_view text) noexcept {
    return text.size() == 5 && text.starts_with("CAM-") && text[4] >= 'A' && text[4] <= 'D';
}

// 1 to kMaximumNumberDigits decimal digits, no sign, no point, no leading zero.
bool IsNumberText(std::string_view text) noexcept {
    if (text.empty() || text.size() > kMaximumNumberDigits) return false;
    if (text.size() > 1 && text.front() == '0') return false;
    return std::all_of(text.begin(), text.end(), [](char character) { return IsDigit(character); });
}

// "0x" and 1 to `maximum_digits` lower case hexadecimal digits.
bool IsHexCodeText(std::string_view text, std::size_t maximum_digits) noexcept {
    if (text.size() < 3 || text.size() > 2 + maximum_digits || !text.starts_with("0x")) return false;
    return std::all_of(text.begin() + 2, text.end(), [](char character) { return IsLowerHexDigit(character); });
}

// The keys whose value is a result code and may therefore be hexadecimal, and how many digits the code may have. 0 for any other key.
std::size_t ResultCodeDigitsOf(std::string_view key) noexcept {
    if (key == "hr" || key == "mtp" || key == "start_ready") return kMaximumResultCodeDigits;
    if (key == "notice_code") return kMaximumNoticeCodeDigits;
    return 0;
}

// Words that a key may not hold: a measurement, an identifier, a path or a secret. A value that is a number or a word is not a
// measurement or an identifier by its shape, so the key is what says what the number is.
constexpr std::array<std::string_view, 24> kRefusedKeyWords{
    "serial", "digest", "sha", "hash", "label", "path", "folder", "secret", "token", "password", "user", "value",
    "map", "tilt", "seam", "delta", "shift", "offset", "scale", "angle", "degree", "pitch", "roll", "position"};
constexpr std::string_view kRefusedKeyWordResidual = "residual";

bool IsKeyText(std::string_view key) noexcept {
    if (key.size() < 2 || key.size() > kMaximumWordChars || !IsLetter(key.front())) return false;
    std::array<char, kMaximumWordChars> lower{};
    for (std::size_t index = 0; index < key.size(); ++index) {
        const char character = key[index];
        if (!IsLetter(character) && !IsDigit(character) && character != '_') return false;
        lower[index] = (character >= 'A' && character <= 'Z') ? static_cast<char>(character - 'A' + 'a') : character;
    }
    const std::string_view lowered(lower.data(), key.size());
    for (const std::string_view word : kRefusedKeyWords) {
        if (lowered.find(word) != std::string_view::npos) return false;
    }
    return lowered.find(kRefusedKeyWordResidual) == std::string_view::npos;
}

// The key whose value may be several words joined by ',': the reasons an estimate was refused for (live_estimate_refused). Each word has the
// shape of a word, and no more than kMaximumListedWords of them are listed.
constexpr std::string_view kWordListKey = "reasons";
constexpr std::size_t kMaximumListedWords = 8;

bool IsWordListText(std::string_view text) noexcept {
    std::size_t count = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = text.find(',', start);
        const std::string_view word = text.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        if (!IsWordText(word) || ++count > kMaximumListedWords) return false;
        if (comma == std::string_view::npos) return true;
        start = comma + 1;
    }
}

bool IsWordToken(std::string_view token) noexcept {
    const std::size_t equals = token.find('=');
    if (equals == std::string_view::npos) return IsWordText(token) || IsAliasText(token);
    const std::string_view key = token.substr(0, equals);
    const std::string_view value = token.substr(equals + 1);
    if (!IsKeyText(key)) return false;
    if (IsWordText(value) || IsAliasText(value) || IsNumberText(value)) return true;
    if (key == kWordListKey && IsWordListText(value)) return true;
    const std::size_t code_digits = ResultCodeDigitsOf(key);
    return code_digits != 0 && IsHexCodeText(value, code_digits);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The heads of the lines that are kept.
//
// The head of a line is its first word, cut at '=' when it is a key=value word; when the first word is a camera alias, the head is the
// word after it. Only a person's press, a step of a capture, the start and the end of a Live View session, a failure and the start and the
// end of the process write the lines of this list, so the number of lines that the file takes follows what a person does. A line whose head
// is not here is refused like a line with a wrong shape, whatever else it holds. Lines that come with every frame or every turn of a loop
// must never be added.
constexpr std::string_view kKeptHeads[] = {
    // The process.
    "lease", "serve_end", "refused", "failed", "agent_shutdown", "agent_peer_refused", "agent_session_fault", "agent_answer_lost",
    "agent_press_ledger",
    // The pair and one-camera capture, every stage of it.
    "capture_pair",
    // The Live View session: its start, its stop and its end.
    "inventory", "inventory_refused", "live_start_failed", "live_start_cancelled", "live_stop_requested", "live_failure_acknowledged",
    "live_session_finished", "live_session_abandoned",
    // The workers of the cameras (after the alias).
    "failure", "thread_failure", "stop_failure", "close_failure", "close", "start_ready", "control_settled", "start_interrupted_by_stop",
    "camera_live_view_ended", "communication_device_unavailable", "communication_session_unavailable", "transfer_error",
    "transport_open_begin", "transport_open_complete", "transport_close_begin", "transport_close_complete", "transport_cancel_begin",
    "transport_cancel_complete", "shutdown_transfers_drained", "shutdown_both_stops_attempted", "peer_camera_end_observation_begin",
    "peer_camera_end_live_off_observed", "peer_camera_end_observation_failed",
    // The estimate of the live position (#467): why one was refused, what put a position in place, what a press of the button came to, and
    // that a shot dropped the one that was running. Written when a person presses, when Live View starts or when a shot is taken, never per frame.
    "live_estimate_refused", "live_estimate_placed", "live_estimate_press", "live_estimate_dropped",
    // The result of a person's press.
    "remake_basis", "recalibration_phase", "recalibration_press_refused", "recalibration_shot_ignored",
    "recalibration_mat_pair_outdated", "recalibration_job_started", "recalibration_job_finished", "recalibration_confirmed",
    "recalibration_decided_composite", "recalibration_composed",
    // The file's own lines.
    "diagnostic_log"};

std::string_view HeadOf(std::string_view line) noexcept {
    std::size_t start = 0;
    for (int word = 0; word < 2; ++word) {
        const std::size_t end = line.find(' ', start);
        const std::string_view token = line.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!IsAliasText(token)) return token.substr(0, token.find('='));
        if (end == std::string_view::npos) return {};
        start = end + 1;
    }
    return {};
}

bool IsKeptHead(std::string_view head) noexcept {
    return !head.empty() && std::any_of(std::begin(kKeptHeads), std::end(kKeptHeads), [head](std::string_view kept) { return kept == head; });
}

// ---------------------------------------------------------------------------------------------------------------------------
// Names of the files.

bool IsDigitRun(std::string_view text, std::size_t maximum) noexcept {
    return !text.empty() && text.size() <= maximum && std::all_of(text.begin(), text.end(), [](char character) { return IsDigit(character); });
}

// diag-<1 to 13 digits>-<1 to 10 digits>.log and nothing else: the only names that count toward the number of files.
bool IsOwnName(std::string_view name) noexcept {
    if (!name.starts_with(kFilePrefix) || !name.ends_with(kFileSuffix)) return false;
    if (name.size() <= kFilePrefix.size() + kFileSuffix.size()) return false;
    const std::string_view body = name.substr(kFilePrefix.size(), name.size() - kFilePrefix.size() - kFileSuffix.size());
    const std::size_t dash = body.find('-');
    if (dash == std::string_view::npos) return false;
    return IsDigitRun(body.substr(0, dash), 13) && IsDigitRun(body.substr(dash + 1), 10);
}

// Thrown when the folder already holds the most files that it may hold. Nothing is removed to make room for another.
struct FolderFull final {};

// How many files of the exact name shape stand directly in the folder, counting no further than `stop_at`. Only a plain file counts: a
// folder, a link or a reparse point of that name does not, and neither does anything of another name. Throws when the folder cannot be read
// to its end, so that a folder that cannot be read is never taken for one with room.
std::size_t CountOwnFiles(const fs::path& folder, std::size_t stop_at) {
    std::size_t count = 0;
    std::error_code error;
    fs::directory_iterator iterator(folder, error);
    for (const fs::directory_iterator end{}; !error && iterator != end && count < stop_at; iterator.increment(error)) {
        const std::wstring native = iterator->path().filename().native();
        std::string narrow;
        bool ascii = true;
        for (const wchar_t character : native) {
            if (character < 0x20 || character > 0x7e) {
                ascii = false;
                break;
            }
            narrow.push_back(static_cast<char>(character));
        }
        if (!ascii || !IsOwnName(narrow)) continue;
        std::error_code kind_error;
        if (!iterator->is_regular_file(kind_error) || kind_error) continue;
        if (detail::IsReparsePoint(iterator->path())) continue;
        ++count;
    }
    if (error) throw RecordStoreError("diagnostic folder cannot be read");
    return count;
}

std::string TimeText(std::chrono::system_clock::time_point at) {
    const long long milliseconds =
        std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(at.time_since_epoch()).count());
    const std::time_t seconds = static_cast<std::time_t>(milliseconds / 1000);
    std::tm parts{};
    if (gmtime_s(&parts, &seconds) != 0) parts = std::tm{};
    std::array<char, 48> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", parts.tm_year + 1900, parts.tm_mon + 1,
        parts.tm_mday, parts.tm_hour, parts.tm_min, parts.tm_sec, static_cast<int>(milliseconds % 1000));
    return std::string(buffer.data());
}

std::string Capped(std::uint64_t value) { return std::to_string(std::min<std::uint64_t>(value, 999999U)); }

// A caller can only make the limits tighter than the constants of the header.
DiagnosticLimits Tightened(const DiagnosticLimits& requested) noexcept {
    DiagnosticLimits limits;
    limits.file_max_bytes = std::clamp<std::size_t>(requested.file_max_bytes, kMinimumFileBytes, kDiagnosticFileMaxBytes);
    limits.files_max = std::clamp<std::size_t>(requested.files_max, 1, kDiagnosticFilesMax);
    limits.retry_after = std::clamp(requested.retry_after, std::chrono::milliseconds{0}, kLongestRetryAfter);
    return limits;
}

} // namespace

bool IsDiagnosticLine(std::string_view line) noexcept {
    if (line.empty() || line.size() > kDiagnosticLineMaxChars) return false;
    std::size_t words = 0;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = line.find(' ', start);
        const std::string_view token = line.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (token.empty()) return false;
        if (++words > kMaximumWords) return false;
        if (!IsWordToken(token)) return false;
        if (end == std::string_view::npos) return true;
        start = end + 1;
    }
}

bool IsKeptDiagnosticLine(std::string_view line) noexcept { return IsDiagnosticLine(line) && IsKeptHead(HeadOf(line)); }

// ---------------------------------------------------------------------------------------------------------------------------
// The file.

struct DiagnosticFile::State {
    State(const TrustedRecordRoot& records_root, const DiagnosticLimits& requested) : root(records_root), limits(Tightened(requested)) {}

    TrustedRecordRoot root;
    DiagnosticLimits limits;
    std::unique_ptr<ExclusiveStream> stream;
    std::size_t bytes_in_file{};
    std::deque<std::string> pending;
    std::optional<std::chrono::steady_clock::time_point> retry_not_before;
    std::uint64_t noted_total{};
    std::uint64_t sequence{};
    std::atomic<std::uint64_t> written{};
    std::atomic<std::uint64_t> refused{};
    std::atomic<std::uint64_t> unwritten{};
    std::atomic<std::uint32_t> files_opened{};

    void CloseStream() noexcept {
        if (!stream) return;
        try {
            stream->Finish();
        } catch (...) {
        }
        stream.reset();
    }

    void WriteBytes(const std::string& text) {
        stream->Write(std::span<const unsigned char>(reinterpret_cast<const unsigned char*>(text.data()), text.size()));
        bytes_in_file += text.size();
    }

    // Counts what is pending as lost and forgets it. Used when the folder is full: the lines are dropped, never held for a place that
    // only a person can make.
    void DropPending() noexcept {
        unwritten += pending.size();
        pending.clear();
    }

    // After a failure the next try waits. A file that was made and then could not be written stays (nothing is removed), so a failure with a
    // file in hand waits the longest time: the files that a failing disk could leave behind are then few.
    void FailedWith(bool a_file_stands) noexcept {
        CloseStream();
        retry_not_before = std::chrono::steady_clock::now() + (a_file_stands ? kLongestRetryAfter : limits.retry_after);
    }

    // Makes the folder when the root is there (never the root) and starts a new file in it, unless the folder already holds the most files
    // that it may hold (FolderFull). Throws on any failure.
    void OpenNewFile() {
        const fs::path& root_path = root.Path();
        detail::RequireReparseFreeChain(root_path);
        std::error_code error;
        if (!fs::is_directory(root_path, error) || error) throw RecordStoreError("diagnostic place is not there");
        const fs::path folder = root_path / kFolderName;
        detail::CheckPathLength(folder / "diag-9999999999999-9999999999.log");
        const bool present = fs::exists(folder, error);
        if (error) throw RecordStoreError("diagnostic folder cannot be inspected");
        if (present) {
            detail::RequireReparseFreeDirectory(root_path, folder);
            if (CountOwnFiles(folder, limits.files_max) >= limits.files_max) throw FolderFull{};
        } else {
            detail::CreateDirectoryExclusive(root_path, folder);
        }
        const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        for (unsigned attempt = 0; attempt < kNameAttempts && !stream; ++attempt) {
            const fs::path file = folder / (std::string(kFilePrefix) + std::to_string(milliseconds) + "-" + std::to_string(++sequence) +
                std::string(kFileSuffix));
            detail::CheckPathLength(file);
            try {
                stream = detail::OpenExclusiveFile(file, detail::StreamSharing::read_only);
            } catch (const std::system_error& failure) {
                if (failure.code().value() != ERROR_FILE_EXISTS && failure.code().value() != ERROR_ALREADY_EXISTS) throw;
            }
        }
        if (!stream) throw RecordStoreError("diagnostic file could not be made");
        bytes_in_file = 0;
        ++files_opened;
    }

    void WriteHeader() {
        WriteBytes(TimeText(std::chrono::system_clock::now()) + " diagnostic_log opened=" + Capped(files_opened.load()) + "\n");
    }

    bool TryOpen() noexcept {
        const auto now = std::chrono::steady_clock::now();
        if (retry_not_before && now < *retry_not_before) return false;
        try {
            OpenNewFile();
            WriteHeader();
            retry_not_before.reset();
            return true;
        } catch (const FolderFull&) {
            CloseStream();
            DropPending();
            retry_not_before = now + limits.retry_after;
            return false;
        } catch (...) {
            FailedWith(stream != nullptr);
            return false;
        }
    }

    // One record into the open file; the next file is started first when this one would pass its limit.
    void PutRecord(const std::string& record) {
        if (bytes_in_file + record.size() > limits.file_max_bytes) {
            CloseStream();
            OpenNewFile();
            WriteHeader();
        }
        WriteBytes(record);
        ++written;
    }

    // Writes what is pending, in order. On a failure the record that failed stays pending (it goes to the next file) and the next try
    // waits. When the folder is full, what is pending is dropped and counted.
    bool Drain() noexcept {
        try {
            while (!pending.empty()) {
                PutRecord(pending.front());
                pending.pop_front();
            }
            return true;
        } catch (const FolderFull&) {
            CloseStream();
            DropPending();
            retry_not_before = std::chrono::steady_clock::now() + limits.retry_after;
            return false;
        } catch (...) {
            FailedWith(stream != nullptr);
            return false;
        }
    }
};

DiagnosticFile::DiagnosticFile(const TrustedRecordRoot& root, const DiagnosticLimits& limits)
    : state_(std::make_unique<State>(root, limits)) {}

DiagnosticFile::~DiagnosticFile() {
    if (state_) state_->CloseStream();
}

bool DiagnosticFile::Append(std::string_view line, std::chrono::system_clock::time_point at) noexcept {
    try {
        State& state = *state_;
        if (!IsKeptDiagnosticLine(line)) {
            ++state.refused;
            return false;
        }
        std::string record = TimeText(at);
        record.push_back(' ');
        record.append(line);
        record.push_back('\n');
        state.pending.push_back(std::move(record));
        if (state.pending.size() > kDiagnosticPendingMaxLines) {
            state.pending.pop_front();
            ++state.unwritten;
        }
        if (!state.stream && !state.TryOpen()) return false;
        return state.Drain();
    } catch (...) {
        ++state_->unwritten;
        return false;
    }
}

void DiagnosticFile::NoteCounts() noexcept {
    try {
        State& state = *state_;
        const std::uint64_t refused = state.refused.load();
        const std::uint64_t unwritten = state.unwritten.load();
        if (refused + unwritten == state.noted_total) return;
        state.noted_total = refused + unwritten;
        (void)Append("diagnostic_log refused=" + Capped(refused) + " unwritten=" + Capped(unwritten), std::chrono::system_clock::now());
    } catch (...) {
    }
}

void DiagnosticFile::CountRefused() noexcept { ++state_->refused; }

void DiagnosticFile::CountUnwritten() noexcept { ++state_->unwritten; }

DiagnosticCounts DiagnosticFile::Counts() const noexcept {
    const State& state = *state_;
    DiagnosticCounts counts;
    counts.written = state.written.load();
    counts.refused = state.refused.load();
    counts.unwritten = state.unwritten.load();
    counts.files_opened = state.files_opened.load();
    return counts;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The file with a thread of its own.

struct DiagnosticLogSink::State {
    struct Item {
        std::chrono::system_clock::time_point at;
        std::string line;
    };

    // The thread is the last member: it starts when everything it uses is made.
    State(const TrustedRecordRoot& root, const DiagnosticLimits& limits) : file(root, limits), worker([this] { Run(); }) {}

    DiagnosticFile file;
    std::mutex mutex;
    std::condition_variable wake;
    std::condition_variable idle;
    std::deque<Item> queue;
    bool stop{false};
    bool busy{false};
    std::thread worker;

    void Run() noexcept {
        auto last_note = std::chrono::steady_clock::now();
        for (;;) {
            Item item;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [this] { return stop || !queue.empty(); });
                if (queue.empty()) break;
                item = std::move(queue.front());
                queue.pop_front();
                busy = true;
            }
            (void)file.Append(item.line, item.at);
            const auto now = std::chrono::steady_clock::now();
            if (now - last_note >= kNoteInterval) {
                file.NoteCounts();
                last_note = now;
            }
            {
                const std::lock_guard<std::mutex> lock(mutex);
                busy = false;
                if (queue.empty()) idle.notify_all();
            }
        }
        file.NoteCounts();
    }
};

DiagnosticLogSink::DiagnosticLogSink(const TrustedRecordRoot& root, const DiagnosticLimits& limits)
    : state_(std::make_unique<State>(root, limits)) {}

DiagnosticLogSink::~DiagnosticLogSink() {
    if (!state_) return;
    {
        const std::lock_guard<std::mutex> lock(state_->mutex);
        state_->stop = true;
    }
    state_->wake.notify_all();
    if (state_->worker.joinable()) state_->worker.join();
}

std::unique_ptr<DiagnosticLogSink> DiagnosticLogSink::ForKnownFolder() noexcept {
    try {
        const TrustedRecordRoot root = TrustedRecordRoot::ForKnownFolder();
        return std::make_unique<DiagnosticLogSink>(root);
    } catch (...) {
        return nullptr;
    }
}

void DiagnosticLogSink::Submit(std::string_view line) noexcept {
    try {
        State& state = *state_;
        if (!IsKeptDiagnosticLine(line)) {
            state.file.CountRefused();
            return;
        }
        bool queued = false;
        {
            const std::lock_guard<std::mutex> lock(state.mutex);
            if (state.queue.size() < kDiagnosticQueueMaxLines) {
                state.queue.push_back(State::Item{std::chrono::system_clock::now(), std::string(line)});
                queued = true;
            }
        }
        if (queued) {
            state.wake.notify_one();
        } else {
            state.file.CountUnwritten();
        }
    } catch (...) {
        state_->file.CountUnwritten();
    }
}

bool DiagnosticLogSink::Flush(std::chrono::milliseconds limit) noexcept {
    try {
        State& state = *state_;
        std::unique_lock<std::mutex> lock(state.mutex);
        return state.idle.wait_for(lock, limit, [&state] { return state.queue.empty() && !state.busy; });
    } catch (...) {
        return false;
    }
}

DiagnosticCounts DiagnosticLogSink::Counts() const noexcept { return state_->file.Counts(); }

} // namespace a0::phase0::record_store
