// Many pair captures in one process (#469, A7): does the process grow, slow down or stop saving as the pairs add up?
//
// What runs: RunWpdAgentStillCapture, the pair capture of the product Agent, N times in a row with one record root, one camera hold session
// and two fake bodies (wpd_still_fake.hpp) that give full-size originals: both preflights, both shutters, both imports and saves, the hold
// records, and the registered composite with its report, made with a condition v3 of the shared rig profile. The setup of every capture is
// made by the product's CaptureSetupFromFrozenView and carries the condition's own position. The rig follows StillRig of
// agent_stage3_capture_agreement_tests.cpp, which is defined inside that .cpp and cannot be included.
//
// What it does NOT go through: WPD and any device, the Live View sessions and the Live loan, the stage 2 session (the live composite and its
// position machine), the stage 3 session (the result it keeps between captures), the pipe, the C# screen, the export, and the tilt against
// the mat. The composite covers the small output region of the camera-free tests, not a full sheet, and the originals are block patterns, not
// photographs. A result here says nothing about the parts that are not run.
//
// Each run folder is removed after it was read, so a disk that fills up and a pairs folder with many entries are not measured. The archived
// hold records stay, as they do in the product. Every file is under a temporary folder of this test (A0_TEST_TMPDIR, else the system's); the
// application's own folder is replaced by the test seam of the record store and is never read or written.
//
// After each pair the working set, the private bytes, the handle count, the thread count and the time of the pair are printed. The last tenth
// of the pairs is then compared with the first tenth (at least kSoakMinimumWindow pairs each), and the run fails when the growth is over a
// line below, when a pair was not saved, or when the next capture would not be allowed. The lines are meaningful for the long run of 300
// pairs; a short run only sees a large growth for each pair.
//
// Arguments: the shared rig profile v2 fixture folder, and the number of pairs.
#include "agent_stage2_harness.hpp"

#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace records = a0::phase0::record_store;
namespace render = a0::m2::render;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
namespace product = a0::phase0::experimental::wpd_agent_product_still_detail;

namespace {

void Must(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// ---------------------------------------------------------------------------------------------------------------------
// The lines. Growth is the median of the last window minus the median of the first window; the first window is the warm-up side of the
// comparison. A median, so that one slow pair or one short-lived pool thread is not the result.
// ---------------------------------------------------------------------------------------------------------------------
constexpr std::size_t kSoakWindowDivisor = 10;    // a window is a tenth of the pairs
constexpr std::size_t kSoakMinimumWindow = 3;     // so that one outlier cannot decide a window of a short run
// Handles and threads must not grow. The allowance is for the system's own pools only. In the long run the windows are 270 pairs apart, so a
// handle left behind by one pair in thirty is over the line.
constexpr double kSoakHandleGrowthLimit = 8.0;
constexpr double kSoakThreadGrowthLimit = 4.0;
// Memory (working set and private bytes): the growth has to be within both lines, the absolute one and the share of the first window. A pair
// decodes two originals of 7360 x 4912 pixels (about 108 MB each as BGR), so one picture that is kept is far over both. 32 MiB over the 270
// pairs between the windows of the long run is about 121 KiB a pair. The share keeps the line tight when the resting process is small.
constexpr double kSoakMemoryGrowthLimitBytes = 32.0 * 1024.0 * 1024.0;
constexpr double kSoakMemoryGrowthLimitRatio = 0.25;
// Time of a pair: a capture that is a quarter slower at the end than at the start is what a person would call the application getting heavy.
// The test has to run alone for this line to mean anything.
constexpr double kSoakPairTimeGrowthLimitRatio = 0.25;

struct SoakSample {
    double pair_ms{};
    double working_set_bytes{};
    double private_bytes{};
    double handles{};
    double threads{};
};

double ThreadsOfThisProcess() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    Must(snapshot != INVALID_HANDLE_VALUE, "the threads can be listed");
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    const DWORD process = GetCurrentProcessId();
    std::size_t count = 0;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID == process) ++count;
    }
    CloseHandle(snapshot);
    Must(count > 0, "this process has a thread");
    return static_cast<double>(count);
}

PROCESS_MEMORY_COUNTERS_EX MemoryOfThisProcess() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    Must(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)) != FALSE,
        "the memory of this process can be read");
    return memory;
}

SoakSample SampleProcess(double pair_ms) {
    SoakSample sample;
    sample.pair_ms = pair_ms;
    // Read before the thread snapshot, which holds a handle of its own while it is open.
    DWORD handles = 0;
    Must(GetProcessHandleCount(GetCurrentProcess(), &handles) != FALSE, "the handle count can be read");
    sample.handles = static_cast<double>(handles);
    const auto memory = MemoryOfThisProcess();
    sample.working_set_bytes = static_cast<double>(memory.WorkingSetSize);
    sample.private_bytes = static_cast<double>(memory.PrivateUsage);
    sample.threads = ThreadsOfThisProcess();
    return sample;
}

double MedianOf(const std::vector<SoakSample>& samples, std::size_t first, std::size_t count, double SoakSample::*member) {
    std::vector<double> values;
    values.reserve(count);
    for (std::size_t i = first; i < first + count; ++i) values.push_back(samples[i].*member);
    std::sort(values.begin(), values.end());
    return values.size() % 2 ? values[values.size() / 2] : (values[values.size() / 2 - 1] + values[values.size() / 2]) / 2.0;
}

// Writes the two windows and one line for each measure, and returns how many measures grew over their line.
int CheckSoakGrowth(const std::vector<SoakSample>& samples, std::ostream& out) {
    const std::size_t window = std::max(samples.size() / kSoakWindowDivisor, kSoakMinimumWindow);
    Must(samples.size() >= 2 * window, "there are pairs enough for two windows that do not overlap");
    struct Measure {
        const char* name;
        double SoakSample::*member;
    };
    const std::array<Measure, 5> measures{{{"pair_ms", &SoakSample::pair_ms}, {"working_set_bytes", &SoakSample::working_set_bytes},
        {"private_bytes", &SoakSample::private_bytes}, {"handles", &SoakSample::handles}, {"threads", &SoakSample::threads}}};
    out << std::fixed << std::setprecision(1);
    for (const bool last : {false, true}) {
        out << "soak_window which=" << (last ? "last" : "first") << " pairs=" << window;
        for (const auto& measure : measures)
            out << ' ' << measure.name << '=' << MedianOf(samples, last ? samples.size() - window : 0, window, measure.member);
        out << std::endl;
    }
    int over = 0;
    for (const auto& measure : measures) {
        const double first = MedianOf(samples, 0, window, measure.member);
        const double last = MedianOf(samples, samples.size() - window, window, measure.member);
        double limit = 0.0;
        if (measure.member == &SoakSample::pair_ms) limit = first * kSoakPairTimeGrowthLimitRatio;
        else if (measure.member == &SoakSample::handles) limit = kSoakHandleGrowthLimit;
        else if (measure.member == &SoakSample::threads) limit = kSoakThreadGrowthLimit;
        else limit = std::min(kSoakMemoryGrowthLimitBytes, first * kSoakMemoryGrowthLimitRatio);
        const bool within = last - first <= limit;
        if (!within) ++over;
        out << "soak_growth measure=" << measure.name << " first=" << first << " last=" << last << " growth=" << (last - first)
            << " limit=" << limit << " verdict=" << (within ? "within" : "over") << std::endl;
    }
    return over;
}

// The lines see a growth for each pair: without this, a comparison that can never fail would look like a process that does not grow.
void TheSoakLinesSeeAGrowth() {
    constexpr double kMiB = 1024.0 * 1024.0;
    const std::vector<SoakSample> flat(20, SoakSample{1000.0, 100.0 * kMiB, 50.0 * kMiB, 200.0, 8.0});
    std::ostringstream discarded;
    Expect(CheckSoakGrowth(flat, discarded) == 0, "lines: a flat series is within every line");
    auto one_handle = flat, four_mib = flat, slower = flat;
    for (std::size_t i = 0; i < flat.size(); ++i) {
        one_handle[i].handles += static_cast<double>(i);
        four_mib[i].private_bytes += 4.0 * kMiB * static_cast<double>(i);
        slower[i].pair_ms += 50.0 * static_cast<double>(i);
    }
    Expect(CheckSoakGrowth(one_handle, discarded) == 1, "lines: one handle more for each pair is over the line");
    Expect(CheckSoakGrowth(four_mib, discarded) == 1, "lines: 4 MiB more for each pair is over the line");
    Expect(CheckSoakGrowth(slower, discarded) == 1, "lines: 50 ms more for each pair is over the line");
}

// ---------------------------------------------------------------------------------------------------------------------
// Full-size originals with a pattern of 8 x 8 pixel blocks (the JPEG's own block size), one seed for each camera.
// ---------------------------------------------------------------------------------------------------------------------
render::BgrImage SoakPattern(std::uint32_t seed) {
    constexpr std::uint32_t kBlock = 8, kWidth = synthetic::kWidth, kHeight = synthetic::kHeight;
    render::BgrImage image{kWidth, kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight * 3)};
    for (std::uint32_t y = 0; y < kHeight; ++y) {
        auto* out = &image.bgr[static_cast<std::size_t>(y) * kWidth * 3];
        for (std::uint32_t x = 0; x < kWidth; ++x) {
            std::uint32_t h = (x / kBlock) * 73856093U ^ (y / kBlock) * 19349663U ^ seed * 83492791U;
            h ^= h >> 13;
            h *= 0x5bd1e995U;
            h ^= h >> 15;
            out[x * 3] = static_cast<std::uint8_t>(40 + h % 176U);
            out[x * 3 + 1] = static_cast<std::uint8_t>(40 + (h >> 8) % 176U);
            out[x * 3 + 2] = static_cast<std::uint8_t>(40 + (h >> 16) % 176U);
        }
    }
    return image;
}

std::array<std::vector<unsigned char>, 2> MakeSoakOriginals(const fs::path& folder) {
    std::array<std::vector<unsigned char>, 2> bytes;
    for (std::uint32_t i = 0; i < 2; ++i) {
        const auto path = folder / (i == 0 ? "a.jpg" : "b.jpg");
        synthetic::WriteJpeg(path, SoakPattern(i + 1));
        bytes[i] = synthetic::ReadBytes(path);
        Must(!bytes[i].empty(), "a synthetic original was encoded");
    }
    Must(bytes[0] != bytes[1], "the two synthetic originals can be told apart");
    return bytes;
}

// ---------------------------------------------------------------------------------------------------------------------
// Two fake bodies, a record root in a folder of the test, and RunWpdAgentStillCapture on them. The record root and the hold session live as
// long as the rig, as they do in one Agent process.
// ---------------------------------------------------------------------------------------------------------------------
struct SoakPair {
    std::string run_id;
    WpdAgentStillCaptureCompletion completion;
    std::optional<m2::SavedFixedCompositeRegistration> verified;
};

class SoakRig {
public:
    explicit SoakRig(std::array<std::vector<unsigned char>, 2> originals)
        : folder_(PrepareFolder()), root_(records::TrustedRecordRoot::ForKnownFolder()), originals_(std::move(originals)) {
        (void)records::EnsureRootFolders(root_);
        const auto location = records::HoldsLocation::From(root_);
        const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
        const auto initial = ReadCameraHolds(holds_, location, aliases, digest_);
        Must(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        const auto& hold = initial.holds.front();
        Must(ReleaseCameraHold(holds_, location, aliases, digest_, hold.hold_serial, false, true, hold.recovery) == ReleaseCameraHoldResult::released,
            "the initial hold is acknowledged");
        // The first run reads the bodies' settings and sends no shutter; the operator's approval of what it read is written.
        const auto settings_run = records::RunId::Check("run-100-1").value();
        {
            const auto first = Run(settings_run, {}, false, nullptr);
            Must(first.settings && first.settings->bodies[0] == first.settings->bodies[1], "both bodies gave their settings");
            const auto approval = WpdAgentCaptureApprovalRecord(digest_, first.settings->bodies[0]);
            records::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(approval.begin(), approval.end()),
                WpdAgentStillClock::now() + std::chrono::seconds{5});
        }
        (void)RemoveRun(settings_run.Str());
    }
    ~SoakRig() { RemoveAll(folder_); }
    SoakRig(const SoakRig&) = delete;
    SoakRig& operator=(const SoakRig&) = delete;

    SoakPair Capture(const WpdAgentStillCaptureSetup& setup) {
        const auto id = records::RunId::Check("run-100-" + std::to_string(++run_serial_)).value();
        SoakPair pair;
        pair.run_id = id.Str();
        pair.completion = Run(id, setup, true, &pair.verified);
        return pair;
    }

    fs::path ReportOf(const std::string& run_id) const { return root_.Path() / "pairs" / run_id / "review" / "uncalibrated-review.json"; }

    // Removes the folder of one run of this rig. False: something of it is left.
    bool RemoveRun(const std::string& run_id) const {
        Must(records::RunId::Check(run_id).has_value(), "only the folder of a run is removed");
        std::error_code error;
        fs::remove_all(root_.Path() / "pairs" / run_id, error);
        return !error;
    }

    std::size_t ClearedHoldRecords() const {
        std::error_code error;
        std::size_t count = 0;
        for (fs::directory_iterator at(root_.Path() / "holds" / "cleared", error), end; !error && at != end; at.increment(error)) ++count;
        return count;
    }

private:
    static fs::path PrepareFolder() {
        const auto path = NewFolder("soak-rig");
        records::test_seam::SetKnownFolderBase(path / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
        return path;
    }

    WpdAgentStillCaptureCompletion Run(const records::RunId& id, const WpdAgentStillCaptureSetup& setup, bool approved,
        std::optional<m2::SavedFixedCompositeRegistration>* verified) {
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, digest_, WpdAgentStillClock::now() + std::chrono::seconds{180}, setup};
        WpdAgentStillCaptureControl control;
        std::array<Fake, 2> body;
        std::array<bool, 2> opened{};
        for (std::size_t i = 0; i < body.size(); ++i) {
            body[i].capture_setting = [](DWORD code) -> std::vector<unsigned char> {
                switch (code) {
                case 0x500e: return {1, 0};
                case 0xd054: return {0};
                case 0x500f: return {100, 0};
                case 0x500d: return {125, 0, 0, 0};
                case 0x5007: return {32, 3};
                case 0x5005: return {2, 0};
                case 0x500b: return {2, 0};
                default: throw std::runtime_error("unexpected synthetic setting");
                }
            };
            body[i].jpeg = originals_[i];
        }
        WpdAgentStillCaptureBoundaries io;
        io.current_registration_digest = [this] { return digest_; };
        // A run without an approval only reads the settings: a settings write hold rises when its first preflight opens.
        bool write_hold = false;
        io.settings_write_hold = [&write_hold] { return write_hold; };
        if (verified) io.verified_review = [verified](const m2::SavedFixedCompositeRegistration& report) { verified->emplace(report); };
        // The lines of the capture are made and dropped. The harness's own Log keeps every line, which would look like a growth.
        io.log = [](std::string_view) {};
        io.open = [&](std::string_view alias, ProductCaptureSession phase) {
            Must(approved || phase == ProductCaptureSession::Preflight, "a run that only reads the settings never opens an exposure session");
            if (!approved) write_hold = true;
            Must(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
            const std::size_t index = alias == "CAM-A" ? 0 : 1;
            Must(!opened[index], "each camera has only one active session");
            opened[index] = true;
            return WpdAgentStillPort{
                [&, index](auto* command) {
                    auto reply = body[index].Emulate(command);
                    DWORD command_id{};
                    if (body[index].current_operation == 0x1009 && reply.results &&
                        command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                        command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                        // The shared fake uses three-byte chunks for small protocol tests; an original is large.
                        Must(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                            "synthetic object returns a practical transfer chunk size");
                    }
                    return reply;
                },
                [&, index] { return opened[index]; },
                [&, index] { opened[index] = false; return true; }};
        };
        return RunWpdAgentStillCapture(request, io, root_, holds_, control);
    }

    fs::path folder_;
    records::TrustedRecordRoot root_;
    CameraHoldSession holds_;
    std::string digest_{std::string(64, 'a')};
    std::array<std::vector<unsigned char>, 2> originals_;
    int run_serial_{1};
};

// One pair: captured, saved, read back from its report, and the next capture allowed. The completion is gone when this returns, so that the
// sample after it does not hold the result of the pair.
bool CaptureOneSoakPair(SoakRig& rig, const WpdAgentStillCaptureSetup& setup, std::size_t index, double& pair_ms, std::string& run_id) {
    const auto begin = std::chrono::steady_clock::now();
    const auto pair = rig.Capture(setup);
    pair_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    run_id = pair.run_id;
    const auto& result = pair.completion.result;
    const bool composite = result.kind == WpdAgentV3ResultKind::Composite && pair.verified.has_value();
    if (!composite || !pair.completion.may_restart) {
        std::string rows;
        for (const auto& row : result.rows) rows += " [" + row.kind + "] " + row.text;
        Expect(false, "pair " + std::to_string(index) + ": saved with a composite (composite=" + (composite ? "1" : "0") +
            " next_capture_allowed=" + (pair.completion.may_restart ? "1" : "0") + "):" + rows);
        return false;
    }
    // The reader checks the originals and the JPEG against the hashes of the report.
    const auto saved = m2::LoadSavedStillReview(rig.ReportOf(pair.run_id));
    const bool registered = saved.fixed_composite_registration.has_value() && saved.pair_id == pair.run_id;
    Expect(registered, "pair " + std::to_string(index) + ": the saved report is the registered one of this capture");
    if (!registered) return false;
    if (index == 1) {
        const auto& record = *saved.fixed_composite_registration;
        std::cout << "soak_composite level=" << std::string(m2::GeometryLevelCode(record.registration.level.level))
                  << " width=" << record.raster.width_pixels << " height=" << record.raster.height_pixels << std::endl;
    }
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    std::size_t requested = 0, completed = 0;
    try {
        if (argc != 3) throw std::invalid_argument("expected the shared rig profile v2 fixture folder and the number of pairs");
        profile_path = fs::path(argv[1]) / "calibrated-draft.json";
        if (ReadAll(profile_path).empty()) throw std::runtime_error("fixture profile is missing");
        requested = std::stoul(argv[2]);
        if (requested < 2 * kSoakMinimumWindow || requested > 100000) throw std::invalid_argument("the number of pairs is out of range");
        TheSoakLinesSeeAGrowth();

        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        const auto settings = MakeSettings("soak-settings", false, kRegion);
        {
            const auto condition = ReadAgentCondition(settings, kHash);
            Must(condition.Read() && condition.source.loaded_v3, "the condition of the test is read");
            // The product's setup of a capture with no drawn plan, then the condition's own position, as an ordinary capture without a
            // hand step carries it.
            auto setup = product::CaptureSetupFromFrozenView(condition, nullptr, std::nullopt,
                AgentUndrawableGeometry{kFrameWidth, kFrameHeight, kFrameWidth * 30 / 100});
            setup.geometry.revision = 1;
            setup.position = ConditionOwnConfirmedPosition(*condition.source.loaded_v3);
            setup.position->serial = 1;

            const auto scratch = NewFolder("soak-originals");
            auto originals = MakeSoakOriginals(scratch);
            RemoveAll(scratch);
            std::cout << "soak_start pairs=" << requested << " original_a_bytes=" << originals[0].size()
                      << " original_b_bytes=" << originals[1].size() << std::endl;
            SoakRig rig(std::move(originals));

            std::vector<SoakSample> samples;
            samples.reserve(requested);
            std::size_t folders_left = 0;
            for (std::size_t index = 1; index <= requested; ++index) {
                double pair_ms = 0.0;
                std::string run_id;
                // The first pair that is not saved ends the run: a hold would refuse every pair after it.
                if (!CaptureOneSoakPair(rig, setup, index, pair_ms, run_id)) break;
                if (!rig.RemoveRun(run_id)) ++folders_left;
                samples.push_back(SampleProcess(pair_ms));
                const auto& sample = samples.back();
                // Flushed for every pair, so that a process that ends here still says how far it came.
                std::cout << "soak_pair index=" << index << " pair_ms=" << static_cast<std::uint64_t>(sample.pair_ms)
                          << " working_set_bytes=" << static_cast<std::uint64_t>(sample.working_set_bytes)
                          << " private_bytes=" << static_cast<std::uint64_t>(sample.private_bytes)
                          << " handles=" << static_cast<std::uint64_t>(sample.handles)
                          << " threads=" << static_cast<std::uint64_t>(sample.threads) << std::endl;
                completed = index;
            }

            const auto peak = MemoryOfThisProcess();
            std::cout << "soak_peak peak_working_set_bytes=" << peak.PeakWorkingSetSize << " peak_pagefile_bytes=" << peak.PeakPagefileUsage
                      << std::endl;
            std::cout << "soak_records cleared_hold_records=" << rig.ClearedHoldRecords() << " run_folders_left=" << folders_left << std::endl;
            Expect(completed == requested, "every pair was saved");
            if (completed == requested) Expect(CheckSoakGrowth(samples, std::cout) == 0, "the growth is within every line");
        }
        RemoveAll(settings);
    } catch (const std::exception& e) {
        ++failures;
        // Without paths: a file system error holds the path of the temporary folder.
        std::cerr << "unexpected exception: " << ErrorSummary(e) << std::endl;
    }
    std::cout << "soak_result requested=" << requested << " saved=" << completed << " checks=" << checks << " failures=" << failures
              << std::endl;
    return failures ? 1 : 0;
}
