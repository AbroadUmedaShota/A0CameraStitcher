// The shots of the one-button recalibration go through the capture that every pair capture goes through (RunWpdAgentStillCapture, with the
// purpose of the shot), on two fake bodies and a record root in a temporary folder. No camera, no pipe, no window, and no real folder.
//
//  - The same orders reach the two bodies, in the same order, for a pair capture and for each of the two calibration purposes: the fake
//    channel of each body logs the operation of every command that it answers, and the three logs are one log. The records that the
//    capture keeps (the holds, the transport, the approval of the settings) have the same names for the three purposes.
//  - What the purpose changes is the end: a pair capture with a condition in its setup composes (the review folder, the verified review
//    given to the host, the level measured); a calibration shot does none of that (no review folder, no verified review, no source for
//    the tilt against the mat), keeps the two verified originals for the desk, and never asks for Live to start again.
//  - A hold that stands before the capture stops all three the same way: no shutter is sent to either body.
//  - A shot of the drawing that a deadline alone stopped is one that the desk can still compose; a shot that a stop of the capture ended is
//    a failure (no originals kept for the desk).
//
// Not here: the stage 2 session, with its live view and its hand position, after a calibration (the live picture of C against the JPEG made with the
// new revision, the same after hand steps, the composite after the decision against an ordinary pair capture, and what a calibration that does not
// end in a revision writes). That is agent_stage4_live_agreement_calibrated_tests.cpp, the second source of this program: main below calls it.
// Arguments: 1 the repository root, 2 the shared rig profile v2 fixture folder.
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Defined in agent_stage4_live_agreement_calibrated_tests.cpp (the second source of this program).
int RunCalibratedLiveAgreementScenes(const std::filesystem::path& fixtures, int& checks_out, int& failures_out);
// Defined in agent_recalibration_mark_tests.cpp (the third source of this program).
int RunRecalibrationMarkScenes(const std::filesystem::path& fixtures, int& checks_out, int& failures_out);

namespace {

namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
namespace m2 = a0::m2::experimental;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
using namespace a0::phase0::experimental;

int checks = 0;
int failures = 0;
void Check(bool value, const std::string& message) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
void Must(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

std::string ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

fs::path repository_root;
std::string rig_fixture;

std::string RigText() {
    using synthetic::detail::WithMatrix;
    return WithMatrix(WithMatrix(rig_fixture, 0, {10, 0, 100, 0, 10, 100}), 1, {10, 0, -5660, 0, 10, 100});
}

// The operation of every command that a body answered, in order (what the capture sent to which body).
struct OperationLog {
    std::mutex mutex;
    std::vector<std::pair<std::size_t, DWORD>> entries;
    void Add(std::size_t body, DWORD operation) {
        std::lock_guard<std::mutex> lock(mutex);
        entries.emplace_back(body, operation);
    }
};

struct RunOutcome {
    WpdAgentStillCaptureCompletion completion;
    std::vector<std::pair<std::size_t, DWORD>> operations;
    int verified_reviews{};
    std::set<std::string> record_names;   // every path under the run's folder, and under the records root outside the runs
};

class CaptureRig {
public:
    // `release_initial_hold`: the hold that a new record root starts with is acknowledged (the usual way); otherwise it stands.
    CaptureRig(const std::string& name, bool release_initial_hold, std::array<std::vector<unsigned char>, 2> originals)
        : folder_(Prepare(name)), root_(records::TrustedRecordRoot::ForKnownFolder()), originals_(std::move(originals)) {
        (void)records::EnsureRootFolders(root_);
        const auto location = records::HoldsLocation::From(root_);
        const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
        const auto initial = ReadCameraHolds(holds_, location, aliases, digest_);
        Must(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        if (release_initial_hold) {
            const auto& hold = initial.holds.front();
            Must(ReleaseCameraHold(holds_, location, aliases, digest_, hold.hold_serial, false, true, hold.recovery) == ReleaseCameraHoldResult::released,
                "the initial hold is acknowledged");
            // The first run reads the bodies' settings and sends no shutter; the approval of what it read is written.
            const auto first = Run(records::RunId::Check("run-100-1").value(), {}, WpdAgentCapturePurpose::pair, false);
            Must(first.completion.settings && first.completion.settings->bodies[0] == first.completion.settings->bodies[1], "both bodies gave their settings");
            const auto approval = WpdAgentCaptureApprovalRecord(digest_, first.completion.settings->bodies[0]);
            records::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(approval.begin(), approval.end()),
                WpdAgentStillClock::now() + std::chrono::seconds{5});
        }
    }
    ~CaptureRig() {
        std::error_code ignored;
        const auto parent = folder_.parent_path();
        if (folder_.filename().native().starts_with(L"a0-agent-live-agreement-")) fs::remove_all(folder_, ignored);
        (void)parent;
    }
    CaptureRig(const CaptureRig&) = delete;
    CaptureRig& operator=(const CaptureRig&) = delete;

    RunOutcome Capture(const WpdAgentStillCaptureSetup& setup, WpdAgentCapturePurpose purpose) {
        return Run(records::RunId::Check("run-100-" + std::to_string(++serial_)).value(), setup, purpose, true);
    }
    [[nodiscard]] const fs::path& Folder() const { return folder_; }
    [[nodiscard]] const records::TrustedRecordRoot& Root() const { return root_; }

private:
    static fs::path Prepare(const std::string& name) {
        auto parent = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent.filename().empty()) parent = parent.parent_path();
        static std::atomic<unsigned long long> sequence{};
        const auto path = parent / ("a0-agent-live-agreement-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
            std::to_string(++sequence));
        fs::create_directories(path);
        records::test_seam::SetKnownFolderBase(path / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
        return path;
    }

    RunOutcome Run(const records::RunId& id, const WpdAgentStillCaptureSetup& setup, WpdAgentCapturePurpose purpose, bool approved) {
        RunOutcome outcome;
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, digest_, WpdAgentStillClock::now() + std::chrono::seconds{180}, setup, purpose};
        WpdAgentStillCaptureControl control;
        OperationLog log;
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
        // #458: the approval no longer stops a capture. A run without one is the run that only reads the settings: a settings write hold
        // rises when its first preflight opens, so both bodies are read and no exposure session is opened.
        bool write_hold = false;
        io.settings_write_hold = [&write_hold] { return write_hold; };
        io.verified_review = [&outcome](const m2::SavedFixedCompositeRegistration&) { ++outcome.verified_reviews; };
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
                    log.Add(index, body[index].current_operation);
                    DWORD command_id{};
                    if (body[index].current_operation == 0x1009 && reply.results &&
                        command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                        command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                        Must(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                            "synthetic object returns a practical transfer chunk size");
                    }
                    return reply;
                },
                [&, index] { return opened[index]; },
                [&, index] {
                    opened[index] = false;
                    return true;
                }};
        };
        outcome.completion = RunWpdAgentStillCapture(request, io, root_, holds_, control);
        outcome.operations = log.entries;
        std::error_code error;
        for (fs::recursive_directory_iterator it(root_.Path(), error), end; !error && it != end; it.increment(error)) {
            auto relative = it->path().lexically_relative(root_.Path()).generic_string();
            outcome.record_names.insert(relative);
        }
        return outcome;
    }

    fs::path folder_;
    records::TrustedRecordRoot root_;
    CameraHoldSession holds_;
    std::string digest_{std::string(64, 'a')};
    std::array<std::vector<unsigned char>, 2> originals_;
    int serial_{1};
};

std::array<std::vector<unsigned char>, 2> MakeOriginals(const fs::path& folder) {
    std::array<std::vector<unsigned char>, 2> bytes;
    const auto frames = synthetic::WriteFrames(folder, synthetic::Flat(128), synthetic::Flat(131));
    bytes[0] = synthetic::ReadBytes(frames.a);
    bytes[1] = synthetic::ReadBytes(frames.b);
    Must(!bytes[0].empty() && !bytes[1].empty() && bytes[0] != bytes[1], "the two synthetic originals can be told apart");
    return bytes;
}

// A setup whose condition is a v3 one (so that a pair capture composes), from the settings folder that the pair review scenes use.
WpdAgentStillCaptureSetup SetupWithCondition(const fs::path& settings_folder) {
    auto condition = synthetic::SampleCondition(settings_folder, RigText(), m2::MountOrientation::normal, synthetic::Raster(560000, 100000, 740000, 260000, 254));
    condition.registration.envelope = {5, 1, 0.5, 2};
    condition.registration.surface_envelope = m2::SurfaceEnvelope{10, 2};
    condition.registration.limits.convergence_px = 0.05;
    condition.registration.limits.minimum_unique_blocks = 2;
    m2::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = settings_folder / std::string(m2::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2::WriteFixedCompositeConditionV3(revisions, condition);
    WpdAgentStillCaptureSetup setup;
    setup.selection = m2::SelectFixedComposite(settings_folder / m2::kFixedCompositeConditionName, synthetic::Hash());
    setup.geometry = m2::PreviewReviewGeometry{460, 307, 229, 3, 11, m2::MountOrientation::normal};
    return setup;
}

const char* PurposeName(WpdAgentCapturePurpose purpose) {
    switch (purpose) {
    case WpdAgentCapturePurpose::pair: return "pair";
    case WpdAgentCapturePurpose::calibration_mat: return "calibration mat";
    case WpdAgentCapturePurpose::calibration_drawing: return "calibration drawing";
    case WpdAgentCapturePurpose::calibration_decided: return "calibration decided";
    case WpdAgentCapturePurpose::one_camera: return "one camera";
    }
    return "?";
}

// The records that a capture keeps, without those of the composite (the review folder and what is in it).
std::set<std::string> WithoutReview(const std::set<std::string>& names) {
    std::set<std::string> kept;
    for (const auto& name : names)
        if (name.find("/review") == std::string::npos) kept.insert(name);
    return kept;
}

// The name of a hold record that a capture has archived, with the serial in it hidden. The serial is drawn at random by the hold session of each rig
// (camera_hold.hpp: NewSerial gives a decimal 32-bit number from 1, NextArchiveSequence a decimal 64-bit one, and a record that cannot be read is
// archived under "unreadable-" and the sequence), so two rigs never archive under the same name. Only that part is hidden: the folder, the alias,
// the kind of the hold and the extension stay in the name (agent_records.cpp: HoldArchiveFile). Any other name is returned as it is.
std::string WithoutHoldSerial(const std::string& name) {
    static const std::regex archived_record(
        R"(^(holds/(?:cleared|released)/(?:CAM-[A-Z]\.(?:power-cycle|card-check)|registration)\.)((?:unreadable-)?[1-9][0-9]{0,19})(\.json)$)");
    static const std::regex archived_unknown(R"(^(holds/released/unknown-)([1-9][0-9]{0,19})()$)");
    std::smatch parts;
    if (std::regex_match(name, parts, archived_record) || std::regex_match(name, parts, archived_unknown))
        return parts[1].str() + "<serial>" + parts[3].str();
    return name;
}

// The records that a capture keeps, by name with the hold serials hidden, and how many records have each name (two holds can differ only by serial).
std::map<std::string, std::size_t> KeptRecordCounts(const std::set<std::string>& names) {
    std::map<std::string, std::size_t> counts;
    for (const auto& name : WithoutReview(names)) ++counts[WithoutHoldSerial(name)];
    return counts;
}

// The names in `from` that `other` has fewer of than `from` (once per record that is missing), each after `mark`.
std::string MissingFrom(const std::map<std::string, std::size_t>& from, const std::map<std::string, std::size_t>& other, const char* mark) {
    std::string missing;
    for (const auto& [name, count] : from) {
        const auto found = other.find(name);
        const std::size_t have = found == other.end() ? 0 : found->second;
        for (std::size_t i = have; i < count; ++i) missing += std::string(" ") + mark + name;
    }
    return missing;
}

void TestTheSameCommandsForEveryPurpose(const fs::path& scratch) {
    const auto originals = MakeOriginals(scratch / "originals");
    const auto setup = SetupWithCondition(scratch / "settings");
    std::map<WpdAgentCapturePurpose, RunOutcome> outcomes;
    const std::array<WpdAgentCapturePurpose, 3> purposes{WpdAgentCapturePurpose::pair, WpdAgentCapturePurpose::calibration_mat, WpdAgentCapturePurpose::calibration_drawing};
    // A rig removes its folder when it goes, and the originals that the shots name are read below, so the rigs stay until the end of the scene.
    std::vector<std::unique_ptr<CaptureRig>> rigs;
    for (const auto purpose : purposes) {
        rigs.push_back(std::make_unique<CaptureRig>(PurposeName(purpose), true, originals));
        outcomes[purpose] = rigs.back()->Capture(setup, purpose);
        const auto& run = outcomes[purpose];
        // The two originals; a pair capture that composes names the composite as well (tests/agent_stage3_capture_tests.cpp: three images, 5c88bc2a).
        const std::size_t expected_images = purpose == WpdAgentCapturePurpose::pair ? 3 : 2;
        Check(run.completion.result.camera_side == WpdAgentV3CameraSide::Complete && run.completion.result.images.size() == expected_images,
            std::string(PurposeName(purpose)) + ": both bodies shot, and both originals are kept");
        Check(!run.operations.empty(), std::string(PurposeName(purpose)) + ": the capture sent commands to the bodies");
    }
    const auto& pair = outcomes[WpdAgentCapturePurpose::pair];
    for (const auto purpose : {WpdAgentCapturePurpose::calibration_mat, WpdAgentCapturePurpose::calibration_drawing}) {
        const auto& run = outcomes[purpose];
        const std::string label = PurposeName(purpose);
        Check(run.operations == pair.operations, label + ": the same commands reach the same bodies in the same order as in a pair capture");
        // Each rig has its own hold session, which draws the serials of the holds at random: the serial in the name of an archived hold is hidden, and
        // the number of records under each name is compared (the kind, the alias and the folder of a hold, and every name in a run, stay exact).
        const auto kept_here = KeptRecordCounts(run.record_names);
        const auto kept_by_pair = KeptRecordCounts(pair.record_names);
        // When the records differ, the failure names them: '+' is kept by this purpose only, '-' by the pair capture only.
        const std::string difference = MissingFrom(kept_here, kept_by_pair, "+") + MissingFrom(kept_by_pair, kept_here, "-");
        Check(kept_here == kept_by_pair, label + ": the capture keeps the same records, by name, as a pair capture (the serial of a hold aside)" + difference);
        Check(run.completion.result.record.past_deadline == pair.completion.result.record.past_deadline, label + ": the deadline is the same");

        // What the purpose changes.
        Check(run.completion.result.kind != WpdAgentV3ResultKind::Composite && run.verified_reviews == 0, label + ": no composite is made and no review is given to the host");
        bool has_review = false;
        for (const auto& name : run.record_names) has_review = has_review || name.find("/review") != std::string::npos;
        Check(!has_review, label + ": no review folder is made in the run");
        Check(run.completion.mat_tilt_sources.empty(), label + ": the level is not measured on the pair");
        Check(!run.completion.may_restart, label + ": the capture does not ask for Live to start again (the flow says when)");
        Check(run.completion.calibration.has_value() && run.completion.calibration->purpose == purpose &&
            run.completion.calibration->end == WpdAgentCalibrationShotEnd::complete, label + ": the end of the shot is given to the desk, as complete");
        if (run.completion.calibration) {
            const auto& shot = *run.completion.calibration;
            Check(shot.run.has_value() && run.completion.run.has_value(), label + ": the run of the pair is given");
            for (std::size_t i = 0; i < 2; ++i) {
                Check(!shot.originals[i].sha256.empty() && fs::exists(shot.originals[i].path) && shot.originals[i].bytes == fs::file_size(shot.originals[i].path),
                    label + ": original " + std::to_string(i) + " is kept, with its SHA-256 and size");
                Check(i < run.completion.result.images.size() && run.completion.result.images[i].sha256 == shot.originals[i].sha256,
                    label + ": the SHA-256 that the result names is the one the desk is given");
            }
            Check(!shot.registration_digest.empty() && shot.condition_sha256 == std::get<m2::LoadedFixedCompositeConditionV3>(*setup.selection.loaded).file_sha256,
                label + ": the shot keeps the registration and the condition that it was taken under");
        }
    }
    // The pair capture itself composes with this setup: what the calibration shots do not do is what this one does.
    Check(pair.completion.result.kind == WpdAgentV3ResultKind::Composite && pair.verified_reviews == 1, "pair: a pair capture with a condition composes and gives the review to the host");
    Check(pair.completion.may_restart && !pair.completion.calibration.has_value(), "pair: a pair capture asks for Live to start again, and has no calibration shot");
    Check(pair.completion.run.has_value(), "pair: the run of the pair is given with the completion (where the record of a composite made on an unchecked calibration is written)");
}

void TestAHoldStopsEveryPurposeTheSame(const fs::path& scratch) {
    const auto originals = MakeOriginals(scratch / "originals-held");
    const auto setup = SetupWithCondition(scratch / "settings-held");
    std::map<WpdAgentCapturePurpose, RunOutcome> outcomes;
    for (const auto purpose : {WpdAgentCapturePurpose::pair, WpdAgentCapturePurpose::calibration_mat, WpdAgentCapturePurpose::calibration_drawing}) {
        CaptureRig rig(std::string("held ") + PurposeName(purpose), false, originals);
        outcomes[purpose] = rig.Capture(setup, purpose);
    }
    const auto& pair = outcomes[WpdAgentCapturePurpose::pair];
    Check(pair.operations.empty(), "held: a hold that stands stops a pair capture before any command is sent to a body");
    for (const auto purpose : {WpdAgentCapturePurpose::calibration_mat, WpdAgentCapturePurpose::calibration_drawing}) {
        const auto& run = outcomes[purpose];
        const std::string label = std::string("held, ") + PurposeName(purpose);
        Check(run.operations.empty(), label + ": no command and so no shutter is sent to either body");
        Check(run.completion.result.camera_side == pair.completion.result.camera_side, label + ": the camera side says what a pair capture says");
        Check(run.completion.result.rows.size() == pair.completion.result.rows.size(), label + ": the rows of the end are those of a pair capture");
        // #466: the rows are those of a pair capture, with the press of the calibration screen in the place of the press of the capture
        // screen (AdaptRowsToCalibrationShotDraft), since the capture button is not on the calibration screen.
        auto expected_rows = pair.completion.result.rows;
        capture_stage_text::AdaptRowsToCalibrationShotDraft(expected_rows);
        for (std::size_t i = 0; i < run.completion.result.rows.size() && i < expected_rows.size(); ++i)
            Check(run.completion.result.rows[i].text == expected_rows[i].text,
                label + ": row " + std::to_string(i) + " is the sentence of a pair capture, with the press of the calibration screen");
        Check(!run.completion.calibration.has_value() || run.completion.calibration->end == WpdAgentCalibrationShotEnd::failed, label + ": the shot ends as a failure");
        Check(run.verified_reviews == 0 && !run.completion.may_restart, label + ": nothing is composed and Live is not asked for");
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "usage: a0_agent_stage4_live_agreement_tests <repository root> <rig profile v2 fixture folder>\n";
        return 2;
    }
    repository_root = argv[1];
    rig_fixture = ReadAll(fs::path(argv[2]) / "calibrated-draft.json");
    if (rig_fixture.empty() || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        std::cerr << "the fixture is missing or COM could not be started\n";
        return 2;
    }
    auto parent = fs::absolute(fs::temp_directory_path()).lexically_normal();
    if (parent.filename().empty()) parent = parent.parent_path();
    const auto scratch = parent / ("a0-agent-live-agreement-scratch-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(scratch);
    const std::pair<const char*, void (*)(const fs::path&)> tests[] = {
        {"TestTheSameCommandsForEveryPurpose", TestTheSameCommandsForEveryPurpose},
        {"TestAHoldStopsEveryPurposeTheSame", TestAHoldStopsEveryPurposeTheSame},
    };
    for (const auto& [name, test] : tests) {
        try {
            test(scratch);
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << '\n';
        }
    }
    std::error_code ignored;
    fs::remove_all(scratch, ignored);
    // The scenes after a calibration, in the second source. Their counts are added.
    int calibrated_checks = 0, calibrated_failures = 0;
    const int calibrated_status = RunCalibratedLiveAgreementScenes(fs::path(argv[2]), calibrated_checks, calibrated_failures);
    checks += calibrated_checks;
    failures += calibrated_failures;
    if (calibrated_status != 0 && calibrated_failures == 0) ++failures;
    // The scenes of the mark of the calibration and of the code of the holds, in the third source. They run after the scenes above (each scene
    // points the known folder at its own temporary folder and does not point it back). Their counts are added.
    int mark_checks = 0, mark_failures = 0;
    const int mark_status = RunRecalibrationMarkScenes(fs::path(argv[2]), mark_checks, mark_failures);
    checks += mark_checks;
    failures += mark_failures;
    if (mark_status != 0 && mark_failures == 0) ++failures;
    std::cout << "agent stage 4 live agreement: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
