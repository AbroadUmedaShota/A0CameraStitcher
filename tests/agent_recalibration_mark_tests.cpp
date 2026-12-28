// The mark of the calibration on a composite, and the code of the capture while the calibration holds the cameras (#351, #439, the
// security reading of K4: HIGH-1, HIGH-2 and MEDIUM-1). No camera, no pipe, no window, and no real folder: every folder is a temporary one
// that stands for the application data folder (the store's test answer), and the bodies are the fake channels of wpd_still_fake.hpp.
//
//  - A pair capture made while the calibration in force is on the side of "unchecked" (HIGH-1): the capture runs through
//    RunWpdAgentStillCapture itself (no stand-in for the job's run and no run folder put into the completion by the test), wrapped by the
//    calibration's WithComposedOnUncheckedMark. The run of the capture keeps state/composed-on-unchecked-calibration.json, the result carries
//    the row `calibrationMark`, and the log never says pair_composed_on_unchecked_record=0. A checked calibration keeps no record.
//  - The composite after a decision (HIGH-2), on the agent's sinks with stand-in computations: when the revision that was written cannot be
//    read again (an empty answer, a throw), the composite is made with the condition of the shot, and its mark is `unknown` (the side of
//    "unchecked"): the row `calibrationMark` and the record stay, the row `calibration` says that the picture was made with the earlier
//    calibration (RecalibrationComposedOnEarlierConditionText), and the log says condition_reread=0. A revision read again that is not the
//    one written gives `unknown` too (condition_revision_matches=0). When it is read again, everything is as it was.
//  - The mark of the composite after a decision, the development window and the agent's desk side by side (#439, the reading L7, LOW-2): the
//    same files in a temporary settings folder (unchecked, checked, the written revision damaged or with a gap in the chain, no record of the
//    mark, a write that did not hold), and what each of the two says about the composite that follows. They agree except where the file
//    says so: when a revision was reported written and another one is in force, the agent says `unknown` and the window says the mark of
//    the revision in force. Neither shows a composite that claims a checked calibration when the revision written cannot be read.
//  - The mark of an ordinary pair capture, the window and the agent's boundary side by side (the readings 48 and 50, M1, M2, H1 to H3): the
//    session gives the boundary the condition that Live draws with, and the mark is that condition's mark. With Live not restarted, restarted
//    under another revision with nothing asked of `calibration` since, and with it asked, the two say the same, and read the condition and its
//    mark once. Where another tool wrote a revision while Live ran, or the settings cannot be read, the agent says `unknown` unless it read the
//    condition's mark while that condition was the revision in force: the cautious difference, fixed in the scenes. The desk keeps the condition
//    its mark was read for together with the mark, and checks it against the revision in force before it names a condition of the session.
//  - The state of the session while the calibration holds the cameras (MEDIUM-1): in the stages computing, result and committing, with the
//    holds unreadable or a hold up, State() answers a state that CheckWpdAgentV3State accepts, with the code of the holds and the calibration's
//    sentence. While the desk composes the capture is shown as running, with the calibration's code.
//
// This file is a source of a test program whose main calls RunRecalibrationMarkScenes (the program has started COM). It reads
// calibrated-draft.json of the shared rig profile v2 fixture folder that it is given.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/recalibration_mat.hpp"
#include "a0/m2/experimental/registration_pose.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/live_placement.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/recalibration_text.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_over.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"
#include "a0/phase0/experimental/wpd_product_live_focus_session.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "agent_recalibration_compose.hpp"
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
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

// Called by the main of the program that this file is a source of. `fixtures`: the shared rig profile v2 fixture folder. The counts of this
// file's checks are given back; the answer is 0 when every check held.
int RunRecalibrationMarkScenes(const std::filesystem::path& fixtures, int& checks_out, int& failures_out);

namespace {

namespace fs = std::filesystem;
namespace rs = a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace m2e = a0::m2::experimental;
namespace rc = a0::m2::experimental::recalibration;
namespace cr = a0::m2::experimental::content_registration;
namespace render = a0::m2::render;
namespace ps = a0::phase0::experimental::pair_synthetic;
using namespace a0::phase0::experimental;
using Code = WpdAgentV3PressCode;

int checks = 0;
int failures = 0;

void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
void Must(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}
bool Exists(const fs::path& path) {
    std::error_code ignored;
    return fs::exists(fs::symlink_status(path, ignored));
}
bool Has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }
std::size_t CountOf(const std::vector<std::string>& lines, const std::string& line) {
    return static_cast<std::size_t>(std::count(lines.begin(), lines.end(), line));
}
bool AnyHas(const std::vector<std::string>& lines, std::string_view part) {
    return std::ranges::any_of(lines, [part](const std::string& line) { return Has(line, part); });
}
// The text of the first row of this kind; empty when there is none.
std::string RowText(const WpdAgentV3Result& result, std::string_view kind) {
    for (const auto& row : result.rows)
        if (row.kind == kind) return row.text;
    return {};
}

std::string rig_fixture;

std::string RigText() {
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(rig_fixture, 0, {10, 0, 100, 0, 10, 100}), 1, {10, 0, -5660, 0, 10, 100});
}
render::OutputRaster Raster() { return ps::Raster(560000, 100000, 740000, 260000, 254); }

// A temporary folder that stands for the application data folder: the store's known folder is <root>\A0CameraStitcher, and the settings
// folder is <root>\A0CameraStitcher\phase0. Removed with everything in it at the end of the scene.
class Sandbox final {
public:
    explicit Sandbox(const std::string& name) {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        root_ = parent_ / ("a0-agent-recal-mark-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
            std::to_string(++sequence));
        fs::create_directories(root_);
        base_ = root_ / "A0CameraStitcher";
        fs::create_directories(base_ / "phase0");
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(DRIVE_FIXED);
    }
    ~Sandbox() {
        std::error_code ignored;
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() == parent_ && normalized.filename().native().starts_with(L"a0-agent-recal-mark-")) fs::remove_all(normalized, ignored);
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;
    [[nodiscard]] const fs::path& Root() const noexcept { return root_; }
    [[nodiscard]] const fs::path& Base() const noexcept { return base_; }
    [[nodiscard]] fs::path Settings() const { return base_ / "phase0"; }
    [[nodiscard]] fs::path Folder(const std::string& name) const {
        const auto path = root_ / name;
        fs::create_directories(path);
        return path;
    }

private:
    fs::path parent_, root_, base_;
};

// A settings folder with the profile and the revision r000001 (the scenes of the agent's recalibration tests).
fs::path MakeSettingsIn(const fs::path& folder) {
    auto condition = ps::SampleCondition(folder, RigText(), m2e::MountOrientation::normal, Raster());
    condition.registration.envelope = {5, 1, 0.5, 2};
    condition.registration.surface_envelope = m2e::SurfaceEnvelope{10, 2};
    condition.registration.limits.convergence_px = 0.05;
    condition.registration.limits.minimum_unique_blocks = 2;
    m2e::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = folder / std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2e::WriteFixedCompositeConditionV3(revisions, condition);
    return folder;
}
std::optional<m2e::LoadedFixedCompositeConditionV3> Active(const fs::path& settings) {
    return m2e::LoadActiveFixedCompositeRevisionV3(settings / std::string(m2e::kFixedCompositeRevisionFolderName), ps::Hash());
}

// =========================================================================================================================================
// HIGH-1: a pair capture through RunWpdAgentStillCapture, with the calibration's mark
// =========================================================================================================================================
struct PairTaken {
    WpdAgentStillCaptureCompletion completion;
    std::vector<std::string> log;
    bool finished{};
};

// Two fake bodies and a record root in a temporary folder (the rig of agent_stage4_live_agreement_tests.cpp): the initial hold is
// acknowledged and the settings that the first run read are approved, so that the next run shoots.
class PairRig {
public:
    PairRig(const std::string& name, std::array<std::vector<unsigned char>, 2> originals)
        : sandbox_(name), root_(rs::TrustedRecordRoot::ForKnownFolder()), originals_(std::move(originals)) {
        (void)rs::EnsureRootFolders(root_);
        const auto location = rs::HoldsLocation::From(root_);
        const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
        const auto initial = ReadCameraHolds(holds_, location, aliases, digest_);
        Must(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        const auto& hold = initial.holds.front();
        Must(ReleaseCameraHold(holds_, location, aliases, digest_, hold.hold_serial, false, true, hold.recovery) == ReleaseCameraHoldResult::released,
            "the initial hold is acknowledged");
        WpdAgentStillCaptureControl control;
        const auto first = Run(rs::RunId::Check("run-100-1").value(), {}, false, holds_, control);
        Must(first.settings && first.settings->bodies[0] == first.settings->bodies[1], "both bodies gave their settings");
        const auto approval = WpdAgentCaptureApprovalRecord(digest_, first.settings->bodies[0]);
        rs::WriteApprovedSettingsExclusive(root_, std::vector<unsigned char>(approval.begin(), approval.end()),
            WpdAgentStillClock::now() + std::chrono::seconds{5});
    }
    PairRig(const PairRig&) = delete;
    PairRig& operator=(const PairRig&) = delete;

    // A pair capture whose job is the job of the capture path (its run calls RunWpdAgentStillCapture), wrapped as the calibration wraps the
    // job of a pair capture at its press (WpdAgentRecalibrationBoundary::mark_pair_job), with `mark` in force.
    PairTaken CaptureWithMark(const WpdAgentStillCaptureSetup& setup, RecalibrationMarkState mark) {
        const auto id = rs::RunId::Check("run-100-" + std::to_string(++serial_)).value();
        PairTaken taken;
        WpdAgentStillCaptureJob job;
        job.run = [this, id, setup](CameraHoldSession& holds, WpdAgentStillCaptureControl& control) {
            return Run(id, setup, true, holds, control);
        };
        job.finish = [&taken](const WpdAgentStillCaptureCompletion&) { taken.finished = true; };
        auto marked = wpd_agent_recalibration_over_detail::WithComposedOnUncheckedMark(std::move(job), mark,
            [&taken](std::string_view line) { taken.log.emplace_back(line); });
        Must(static_cast<bool>(marked.run) && static_cast<bool>(marked.finish), "the job keeps its run and its finish");
        WpdAgentStillCaptureControl control;
        taken.completion = marked.run(holds_, control);
        marked.finish(taken.completion);
        return taken;
    }
    [[nodiscard]] const rs::TrustedRecordRoot& Root() const { return root_; }

private:
    WpdAgentStillCaptureCompletion Run(const rs::RunId& id, const WpdAgentStillCaptureSetup& setup, bool approved, CameraHoldSession& holds,
        WpdAgentStillCaptureControl& control) {
        WpdAgentStillCaptureRequest request{id, {"CAM-A", "CAM-B"}, digest_, WpdAgentStillClock::now() + std::chrono::seconds{180}, setup,
            WpdAgentCapturePurpose::pair};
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
        return RunWpdAgentStillCapture(request, io, root_, holds, control);
    }

    Sandbox sandbox_;
    rs::TrustedRecordRoot root_;
    CameraHoldSession holds_;
    std::string digest_{std::string(64, 'a')};
    std::array<std::vector<unsigned char>, 2> originals_;
    int serial_{1};
};

std::array<std::vector<unsigned char>, 2> MakeOriginals(const fs::path& folder) {
    std::array<std::vector<unsigned char>, 2> bytes;
    const auto frames = ps::WriteFrames(folder, ps::Flat(128), ps::Flat(131));
    bytes[0] = ps::ReadBytes(frames.a);
    bytes[1] = ps::ReadBytes(frames.b);
    Must(!bytes[0].empty() && !bytes[1].empty() && bytes[0] != bytes[1], "the two synthetic originals can be told apart");
    return bytes;
}

// A setup whose condition is a v3 one, so that a pair capture composes.
WpdAgentStillCaptureSetup SetupWithCondition(const fs::path& settings_folder) {
    MakeSettingsIn(settings_folder);
    WpdAgentStillCaptureSetup setup;
    setup.selection = m2e::SelectFixedComposite(settings_folder / m2e::kFixedCompositeConditionName, ps::Hash());
    setup.geometry = m2e::PreviewReviewGeometry{460, 307, 229, 3, 11, m2e::MountOrientation::normal};
    return setup;
}

void ScenePairCaptureKeepsTheRecord() {
    const Sandbox scratch("pair-scratch");
    const auto originals = MakeOriginals(scratch.Folder("originals"));
    const auto setup = SetupWithCondition(scratch.Folder("settings"));
    for (const auto mark : {RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met, RecalibrationMarkState::unknown}) {
        const std::string label = "pair capture on " + std::string(RecalibrationMarkStateCode(mark));
        PairRig rig(std::string("pair-") + std::string(RecalibrationMarkStateCode(mark)), originals);
        const auto taken = rig.CaptureWithMark(setup, mark);
        const auto& completion = taken.completion;
        Check(taken.finished, label + ": the job was finished");
        Check(completion.result.kind == WpdAgentV3ResultKind::Composite, label + ": the pair capture composed");
        Check(completion.run.has_value(), label + ": the worker gave the run folder of the pair capture to the completion");
        Check(RowText(completion.result, "calibrationMark") == RecalibrationComposedOnUncheckedRow(mark).value_or(std::string{"-"}),
            label + ": the result carries the row calibrationMark, in the shared sentence");
        if (completion.run) {
            Check(completion.run->Path().parent_path().parent_path() == rig.Root().Path(), label + ": the run is a run of the records root");
            const auto record = completion.run->Path() / "state" / "composed-on-unchecked-calibration.json";
            Check(Exists(record), label + ": the run keeps state/composed-on-unchecked-calibration.json");
            Check(ReadAll(record) == wpd_agent_recalibration_desk_detail::ComposedOnUncheckedRecordText(mark),
                label + ": the record says the state and the code of the mark");
        }
        Check(CountOf(taken.log, "pair_composed_on_unchecked=1 mark_state=" + std::string(RecalibrationMarkStateCode(mark))) == 1,
            label + ": the log says it once");
        Check(CountOf(taken.log, "pair_composed_on_unchecked_record=0") == 0, label + ": the log never says that the record was not written");
    }
    {
        PairRig rig("pair-checked", originals);
        const auto taken = rig.CaptureWithMark(setup, RecalibrationMarkState::checked);
        const auto& completion = taken.completion;
        Check(taken.finished && completion.result.kind == WpdAgentV3ResultKind::Composite, "pair capture on checked: the pair capture composed");
        Check(RowText(completion.result, "calibrationMark").empty(), "pair capture on checked: no row calibrationMark");
        Check(!completion.run || !Exists(completion.run->Path() / "state" / "composed-on-unchecked-calibration.json"),
            "pair capture on checked: no record is kept");
        Check(taken.log.empty(), "pair capture on checked: nothing is logged about the mark");
    }
}

// =========================================================================================================================================
// HIGH-2: the composite after a decision, judged by the condition it was made with
// =========================================================================================================================================
// The stand-in for the computation (the scenes of agent_stage4_recalibration_tests.cpp, the mode `ready` only): the real pieces after the
// estimate on a proposal that says "verified". The job turns it into an unchecked calibration (the creation check could not be made).
constexpr const char* kRecord = "{\"schema\":\"test-record\"}";
constexpr const char* kMeasuredAt = "2000-01-01T00:00:00Z";

render::Point Project(const render::Matrix3& h, render::Point x) {
    render::Point p{};
    if (!render::TryTransform(h, x, p)) throw std::runtime_error("projection failed");
    return p;
}
cr::PoseParameters PoseForShift(const render::CameraProjection& camera_b, double shift_mm) {
    const cr::PoseModel model(camera_b);
    const render::Point x0{934, 236};
    const auto target = Project(camera_b.document_to_image, {x0.x - shift_mm, x0.y});
    const auto at = [&](double tx) { return Project(model.CameraHomography(cr::PoseParameters{0, 0, 0, tx, 0, 0}), x0).x - target.x; };
    double a = 0, b = 1;
    for (int i = 0; i < 6; ++i) {
        const double fa = at(a), fb = at(b);
        if (fa == fb) break;
        const double c = b - fb * (b - a) / (fb - fa);
        a = b;
        b = c;
    }
    return cr::PoseParameters{0, 0, 0, b, 0, 0};
}
rc::Proposal ReadyProposal(const rc::Inputs& in) {
    if (in.progress)
        for (const auto stage : {rc::Stage::wide_search, rc::Stage::fine_fit}) in.progress(stage);
    const auto parent = a0::m2::RigProfileV2::Parse(in.profile_bytes).ValidateCalibrationForEvaluation(in.active.raster, render::Resampling::bilinear);
    const auto pose = PoseForShift(parent.camera_b, 30.0);
    const rc::ProfileFit fit{0.1, 0.3, 50};
    auto p = rc::ProposeFromPose(in, pose, fit, kRecord);
    p.wide_performed = true;
    p.wide.determined = true;
    p.wide.tiles_agreed = 21;
    p.wide.correspondences = 14;
    p.wide.pose = cr::PoseParameters{0, 0, 0.8, 30.0, -1.7, 0};
    p.wide.residual_rms_mm = 1.25;
    p.wide.residual_max_mm = 3.5;
    p.fine_raster = in.active.raster;
    if (in.progress) in.progress(rc::Stage::verify);
    p.estimate.state = cr::RegistrationState::verified;
    p.estimate.has_estimate = true;
    p.verification.performed = true;
    p.verification.limit_px = in.active.registration.limits.convergence_px;
    p.verification.state = cr::RegistrationState::verified;
    p.verification.passed = true;
    p.ready = p.candidate.has_value() && p.refusals.empty();
    return p;
}
rc::MatGridReading FakeReading(std::size_t camera) {
    const double d = static_cast<double>(camera) + 1.0;
    rc::MatGridReading r;
    r.measured = true;
    r.lattice_to_plane = {0.0101 * d, 0.00031 * d, -0.2127 * d, -0.00027 * d, 0.0099 * d, -0.1043 * d, 0.000001 * d, -0.0000007 * d, 1.0};
    r.tilt_deg_by_method = {1.25 * d, 1.3 * d, 1.21 * d};
    r.tilt_deg = 1.25 * d;
    r.method_spread_deg = 0.0937 * d;
    r.fit = rc::ProfileFit{0.41 * d, 1.73 * d, static_cast<unsigned>(2000 + camera)};
    r.visible_fraction = 0.35 * d;
    r.lines = {static_cast<unsigned>(21 + camera), static_cast<unsigned>(17 + camera)};
    r.settle_step_px = 0.0123 * d;
    for (int k = 0; k < 5 + static_cast<int>(camera); ++k)
        r.nodes.push_back(rc::mat::IntersectionNode{k - 2, 3 * k - 1, rc::mat::Point{0.01 * k * d - 0.07, -0.02 * k * d + 0.031}});
    return r;
}
RecalibrationComputation ReadyComputation() {
    RecalibrationComputation c;
    c.propose = [](const rc::Inputs& in) { return ReadyProposal(in); };
    c.measure_grid = [](const render::BgrImage&, std::string_view alias, const render::CameraProjection&) {
        return FakeReading(alias == "CAM-A" ? 0 : 1);
    };
    c.propose_from_mat = [](const rc::Inputs& in, const std::array<rc::MatGridReading, 2>&, const std::array<std::string, 2>&, std::int64_t) {
        return ReadyProposal(in);
    };
    return c;
}

RecalibrationHostFacts GoodHostFacts() {
    RecalibrationHostFacts facts;
    facts.live_running = true;
    facts.composite_ready = true;
    facts.condition_available = true;
    facts.condition_sha256 = "c";
    facts.registration_sha256 = "r";
    return facts;
}

rs::RecordRun MakeRun(unsigned number) {
    const auto root = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(root);
    const auto id = rs::RunId::Check("run-1700000000000-" + std::to_string(number));
    if (!id) throw std::runtime_error("test run id");
    return rs::RecordRun::CreateExclusive(root, *id);
}

// What the reader of the condition answers after the revision was written. `as_is`: the revision in force (the product's reader);
// `empty`: nothing (the product's reader after a failure); `throws`: an exception; `earlier`: the revision r000001, not the one written.
enum class ConditionAnswer { as_is, empty, throws, earlier };

const char* AnswerName(ConditionAnswer answer) {
    switch (answer) {
    case ConditionAnswer::as_is: return "read again";
    case ConditionAnswer::empty: return "read again as empty";
    case ConditionAnswer::throws: return "read again with a throw";
    case ConditionAnswer::earlier: return "read again as the earlier revision";
    }
    return "?";
}

// The desk on the agent's sinks, from the first shot to the composite after the decision (a short form of DriveWorld of
// agent_stage4_recalibration_tests.cpp). The reader of the condition is the only boundary that the scene changes, and, for the scenes that
// set the window beside the agent, `after_write`: it is called once, on the host thread, at the first read of the mark after the revision
// r000002 was written, with the settings folder of the scene (a temporary folder), and changes what the disk holds from then on.
class DeskWorld {
public:
    DeskWorld(unsigned first_run_number, ConditionAnswer answer, std::function<void(const fs::path&)> after_write = {})
        : sandbox_("desk"), answer_(answer), after_write_(std::move(after_write)) {
        settings_ = MakeSettingsIn(sandbox_.Settings());
        const auto first = Active(settings_);
        Must(first.has_value() && first->condition.revision.sequence == 1, "the settings hold the revision r000001");
        earlier_ = first;
        mat_frames_ = ps::WriteFrames(sandbox_.Folder("mat-pair"), ps::Flat(60), ps::Flat(200));
        drawing_frames_ = ps::WriteFrames(sandbox_.Folder("drawing-pair"), ps::Flat(128), ps::Flat(131));
        mat_run_ = MakeRun(first_run_number);
        drawing_run_ = MakeRun(first_run_number + 1);
        setup_.selection = m2e::SelectFixedComposite(settings_ / m2e::kFixedCompositeConditionName, ps::Hash());
        setup_.geometry = m2e::PreviewReviewGeometry{460, 307, 229, 3, 11, m2e::MountOrientation::normal};
        facts.flow = GoodHostFacts();
        facts.flow.condition_sha256 = first->file_sha256;
        facts.flow.registration_sha256 = std::string(64, '7');
        facts.sessions_closed = true;
        facts.sequence_in_force = 1;

        WpdAgentRecalibrationBoundaries b;
        b.job_sink = [this](const rs::RecordRun& run) -> std::unique_ptr<RecalibrationRecordSink> {
            return std::make_unique<WpdAgentRecalibrationRecordSink>(run, [this](std::string_view line) { AddLog(line); });
        };
        b.confirm_sink = [](const rs::RecordRun& run, const std::string& profile) -> std::unique_ptr<RecalibrationConfirmSink> {
            const auto records = rs::TrustedRecordRoot::ForKnownFolder();
            return std::make_unique<WpdAgentRecalibrationConfirmSink>(rs::TrustedSettingsRoot::ForSameKnownFolder(records), run,
                *rs::ProfileSha256::Check(profile), ps::Hash());
        };
        b.read_mark = [this] {
            ++mark_reads_;
            if (after_write_ && !after_write_done_ &&
                Exists(settings_ / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(2))) {
                after_write_done_ = true;
                try {
                    after_write_(settings_);
                } catch (const std::exception& error) {
                    after_write_error_ = error.what();
                }
            }
            return ReadRecalibrationMarkFromFolders(settings_, EarlierRecords(), ps::Hash());
        };
        b.read_condition = [this]() -> std::optional<m2e::LoadedFixedCompositeConditionV3> {
            ++condition_reads_;
            switch (answer_) {
            case ConditionAnswer::as_is: return Active(settings_);
            case ConditionAnswer::empty: return std::nullopt;
            case ConditionAnswer::throws: throw std::runtime_error("the condition cannot be read in this scene");
            case ConditionAnswer::earlier: return earlier_;
            }
            return std::nullopt;
        };
        b.compose_pair = a0::phase0::experimental::RecalibrationTestCompose();
        b.settings_read_folder = settings_;
        b.hash = ps::Hash();
        b.computation = ReadyComputation();
        b.lifetime_permits = [] { return true; };
        b.utc_now = [] { return std::string(kMeasuredAt); };
        b.seed = [n = std::uint64_t{41}]() mutable { return n += 2; };
        b.thread_count = 2;
        b.log = [this](std::string_view line) { AddLog(line); };
        desk = std::make_unique<WpdAgentRecalibrationDesk>(std::move(b));
        // What the boundary over the desk does when the session first gives a condition (WpdAgentRecalibrationOver::Facts, which reads the mark for
        // the session's condition once the revision in force is known to be that one): the settings hold the revision that the session read,
        // whatever the reader answers after the write, so the mark is read for it.
        desk->RefreshMark(facts.flow.condition_sha256);
    }
    ~DeskWorld() { desk.reset(); }
    DeskWorld(const DeskWorld&) = delete;
    DeskWorld& operator=(const DeskWorld&) = delete;

    [[nodiscard]] WpdAgentCalibrationShot Shot(WpdAgentCapturePurpose purpose) const {
        const bool mat = purpose == WpdAgentCapturePurpose::calibration_mat;
        const auto& frames = mat ? mat_frames_ : drawing_frames_;
        WpdAgentCalibrationShot shot;
        shot.purpose = purpose;
        shot.end = WpdAgentCalibrationShotEnd::complete;
        shot.registration_digest = facts.flow.registration_sha256;
        shot.condition_sha256 = facts.flow.condition_sha256;
        shot.run = mat ? mat_run_ : drawing_run_;
        shot.setup = setup_;
        shot.originals[0] = WpdAgentVerifiedOriginal{"CAM-A", frames.a, ps::Sha(frames.a), fs::file_size(frames.a)};
        shot.originals[1] = WpdAgentVerifiedOriginal{"CAM-B", frames.b, ps::Sha(frames.b), fs::file_size(frames.b)};
        return shot;
    }
    [[nodiscard]] std::uint32_t Serial() const { return desk->StateOf(facts).flow_serial; }
    [[nodiscard]] std::uint32_t OutcomeId() const {
        const auto state = desk->StateOf(facts);
        return state.outcome ? state.outcome->outcome_id : 0;
    }
    bool Press(const RecalibrationFlowEvent& event) {
        const auto step = desk->Judge(event, facts);
        if (!step.accepted) return false;
        (void)desk->Adopt(step, facts);
        return true;
    }
    template<class Done>
    bool Pump(Done done, std::chrono::seconds limit) {
        const auto end = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) return false;
            auto tick = desk->Advance(facts);
            if (tick.composed) composed = std::move(tick.composed);
            if (tick.condition_written) condition_written = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return true;
    }
    // The first shot, the second shot, the job: the result of the stand-in computation (an unchecked calibration).
    bool ToResult() {
        if (!Press(RecalibrationFlowEvent::Open()) || !Press(RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, Serial()))) return false;
        (void)desk->ShotEnded(Shot(WpdAgentCapturePurpose::calibration_mat), facts);
        if (!Press(RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, Serial()))) return false;
        (void)desk->ShotEnded(Shot(WpdAgentCapturePurpose::calibration_drawing), facts);
        return Pump([this] { return desk->Phase() == RecalibrationPhase::result; }, std::chrono::seconds(600));
    }
    bool DecideUseUnchecked() {
        return Press(RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, Serial(), OutcomeId()));
    }
    std::vector<std::string> LogCopy() {
        std::lock_guard<std::mutex> lock(log_mutex_);
        return log_;
    }
    [[nodiscard]] const fs::path& Settings() const { return settings_; }
    // The folder of the earlier records of the window's calibration, which does not exist: a mark that is not found stays `unknown`.
    [[nodiscard]] fs::path EarlierRecords() const { return sandbox_.Root() / "earlier-records"; }
    [[nodiscard]] bool AfterWriteDone() const { return after_write_done_; }
    [[nodiscard]] const std::string& AfterWriteError() const { return after_write_error_; }
    [[nodiscard]] const rs::RecordRun& DrawingRun() const { return *drawing_run_; }
    [[nodiscard]] int ConditionReads() const { return condition_reads_.load(); }
    [[nodiscard]] int MarkReads() const { return mark_reads_.load(); }
    [[nodiscard]] const std::optional<m2e::LoadedFixedCompositeConditionV3>& Earlier() const { return earlier_; }

    WpdAgentRecalibrationFacts facts;
    std::unique_ptr<WpdAgentRecalibrationDesk> desk;
    std::optional<std::pair<WpdAgentV3Result, WpdAgentCapturePurpose>> composed;
    bool condition_written{};

private:
    void AddLog(std::string_view line) {
        std::lock_guard<std::mutex> lock(log_mutex_);
        log_.emplace_back(line);
    }
    Sandbox sandbox_;
    ConditionAnswer answer_;
    std::function<void(const fs::path&)> after_write_;
    bool after_write_done_{};
    std::string after_write_error_;
    fs::path settings_;
    std::optional<m2e::LoadedFixedCompositeConditionV3> earlier_;
    ps::Frames mat_frames_, drawing_frames_;
    std::optional<rs::RecordRun> mat_run_, drawing_run_;
    WpdAgentStillCaptureSetup setup_;
    std::atomic<int> condition_reads_{0};
    std::atomic<int> mark_reads_{0};
    std::mutex log_mutex_;
    std::vector<std::string> log_;
};

// The judgement alone (DecidedComposeMarkOf), on a revision read from a settings folder.
void SceneDecidedComposeMarkOf() {
    const Sandbox sandbox("judge");
    const auto settings = MakeSettingsIn(sandbox.Settings());
    const auto loaded = Active(settings);
    Must(loaded.has_value(), "the settings hold a revision");
    using Judged = wpd_agent_recalibration_desk_detail::DecidedComposeMark;
    const auto judge = [](RecalibrationMarkState mark, bool use_written, const std::optional<m2e::LoadedFixedCompositeConditionV3>& used,
                           std::string_view written) { return wpd_agent_recalibration_desk_detail::DecidedComposeMarkOf(mark, use_written, used, written); };
    const auto same = [](const Judged& d, RecalibrationMarkState mark, bool reread, bool matches) {
        return d.mark == mark && d.condition_reread == reread && d.revision_matches == matches;
    };
    // Nothing was written, and nothing says which condition the mark was read for: the mark read is not known to be the composite's mark, so it
    // is unknown, whatever was read (the earlier tests of this function took it as it stood: that is how a mark was taken for a condition that it
    // was not read for). With the condition that it was read for given, see below.
    Check(same(judge(RecalibrationMarkState::unchecked, false, std::nullopt, ""), RecalibrationMarkState::unknown, false, false),
        "judge: without a revision written and with no condition that the mark was read for, the mark is unknown");
    Check(same(judge(RecalibrationMarkState::not_calibrated, false, loaded, ""), RecalibrationMarkState::unknown, true, false),
        "judge: without a revision written and with no condition that the mark was read for, what was read does not count");
    // Written, and read again as that revision: the mark read after the write is the composite's.
    Check(same(judge(RecalibrationMarkState::checked, true, loaded, loaded->file_sha256), RecalibrationMarkState::checked, true, true),
        "judge: the revision written and read again keeps the mark read after the write");
    Check(same(judge(RecalibrationMarkState::unchecked, true, loaded, loaded->file_sha256), RecalibrationMarkState::unchecked, true, true),
        "judge: an unchecked mark of the revision read again stays unchecked");
    // Written and not read again: unknown, never the mark of the new revision.
    for (const auto mark : {RecalibrationMarkState::checked, RecalibrationMarkState::not_calibrated, RecalibrationMarkState::unchecked})
        Check(same(judge(mark, true, std::nullopt, loaded->file_sha256), RecalibrationMarkState::unknown, false, false),
            "judge: a revision written and not read again is unknown (" + std::string(RecalibrationMarkStateCode(mark)) + " read)");
    // Written, and what was read is another revision (or nothing says what was written): unknown.
    Check(same(judge(RecalibrationMarkState::checked, true, loaded, std::string(64, 'f')), RecalibrationMarkState::unknown, true, false),
        "judge: a revision read again that is not the one written is unknown");
    Check(same(judge(RecalibrationMarkState::checked, true, loaded, ""), RecalibrationMarkState::unknown, true, false),
        "judge: a revision read again when nothing says which was written is unknown");
    // Nothing was written. The composite is made with the condition in force when the composing began (every decision reads it), or with the
    // shot's own condition when that could not be read. The mark read stands only when it was read for that condition (`mark_for`: the condition
    // that the desk keeps with its mark, WpdAgentRecalibrationDesk::MarkConditionSha256); a revision in force that is another one than the shot's (written by another
    // tool while the result was on the screen) has a mark that this desk did not read.
    const std::string at_shot(64, 'f');
    const std::string elsewhere(64, 'e');
    const auto judge_unwritten = [&](RecalibrationMarkState mark, const std::optional<m2e::LoadedFixedCompositeConditionV3>& used,
                                     std::string_view shot, std::string_view mark_for) {
        return wpd_agent_recalibration_desk_detail::DecidedComposeMarkOf(mark, false, used, "", shot, mark_for);
    };
    // The condition in force was read.
    Check(same(judge_unwritten(RecalibrationMarkState::unchecked, loaded, loaded->file_sha256, loaded->file_sha256), RecalibrationMarkState::unchecked, true, true),
        "judge: nothing written, the revision in force is the one of the shot and the mark was read for it: the mark read stays");
    Check(same(judge_unwritten(RecalibrationMarkState::checked, loaded, at_shot, at_shot), RecalibrationMarkState::unknown, true, false),
        "judge: nothing written, the revision in force is not the one of the shot: unknown");
    Check(same(judge_unwritten(RecalibrationMarkState::checked, loaded, loaded->file_sha256, elsewhere), RecalibrationMarkState::unknown, true, false),
        "judge: nothing written, the mark was read for another condition than the one the composite is made with: unknown");
    // The condition in force was read and is not the shot's, and the mark was read for exactly that condition (not for the shot's): the mark is
    // the in-force condition's, but the picture is not made by the flow's own shot condition, and the desk does not take that for a match.
    Check(same(judge_unwritten(RecalibrationMarkState::checked, loaded, at_shot, loaded->file_sha256), RecalibrationMarkState::unknown, true, false),
        "judge: nothing written, the revision in force is not the shot's and the mark was read for the revision in force: still unknown");
    Check(same(judge_unwritten(RecalibrationMarkState::unchecked, loaded, at_shot, loaded->file_sha256), RecalibrationMarkState::unknown, true, false),
        "judge: the same with an unchecked mark: unknown, not the mark read");
    Check(same(judge_unwritten(RecalibrationMarkState::checked, loaded, loaded->file_sha256, ""), RecalibrationMarkState::unknown, true, false),
        "judge: nothing written, nothing says which condition the mark was read for: unknown");
    Check(same(judge_unwritten(RecalibrationMarkState::not_calibrated, loaded, "", loaded->file_sha256), RecalibrationMarkState::not_calibrated, true, true),
        "judge: nothing written and the shot does not say its condition: the mark read for the condition in force stays");
    // The condition in force could not be read (no reader, an empty answer or a throw): the composite is made with the condition of the shot.
    Check(same(judge_unwritten(RecalibrationMarkState::unchecked, std::nullopt, at_shot, at_shot), RecalibrationMarkState::unchecked, false, true),
        "judge: nothing written and nothing read, the mark was read for the shot's condition: the mark read stays, and the log says that nothing was read");
    for (const auto mark : {RecalibrationMarkState::checked, RecalibrationMarkState::not_calibrated, RecalibrationMarkState::unchecked})
        Check(same(judge_unwritten(mark, std::nullopt, at_shot, elsewhere), RecalibrationMarkState::unknown, false, false),
            "judge: nothing written and nothing read, the mark was read for another condition than the shot's: unknown (" + std::string(RecalibrationMarkStateCode(mark)) + " read)");
    Check(same(judge_unwritten(RecalibrationMarkState::checked, std::nullopt, at_shot, ""), RecalibrationMarkState::unknown, false, false),
        "judge: nothing written and nothing read, nothing says which condition the mark was read for: unknown");
    Check(same(judge_unwritten(RecalibrationMarkState::checked, std::nullopt, "", at_shot), RecalibrationMarkState::unknown, false, false),
        "judge: nothing written and nothing read, the shot does not say its condition either: unknown");
}

// The sentence of the row `calibration` when the revision could not be read again.
void SceneEarlierConditionSentence() {
    const auto text = RecalibrationComposedOnEarlierConditionText(2);
    Check(text == "校正を更新しました（改訂 2）。新しい校正を読み直せなかったため、図面の写真は前の校正で合成しました。",
        "sentence: the row says the revision written and that the picture was made with the earlier calibration");
    Check(Has(RecalibrationComposedOnEarlierConditionText(12), "改訂 12") && Has(text, "前の校正"), "sentence: the number is the revision's");
    Check(text != RecalibrationConfirmedText(2, RecalibrationUnverifiedKind::none) && text != RecalibrationConfirmedText(2, RecalibrationUnverifiedKind::unchecked),
        "sentence: it is not the line of a revision that the picture was made with");
    Check(text.size() <= 512 && !wpd_agent_still_capture_detail::FitPipeTextOrEmpty(text).empty(), "sentence: the pipe's rules take it as it is");
    Check(wpd_agent_still_capture_detail::FitPipeTextOrEmpty(RecalibrationComposedOnEarlierConditionText(4294967295u)).size() > 0,
        "sentence: the largest number is taken too");
    for (const char* bad : {"合格", "通った", "成功", "良い", "保証", "CAM-", "HWND", "run-"}) Check(!Has(text, bad), std::string("sentence: no ") + bad);
}

void SceneDecidedComposite(ConditionAnswer answer, unsigned first_run_number) {
    const std::string label = std::string("decided composite, ") + AnswerName(answer);
    DeskWorld world(first_run_number, answer);
    Must(world.ToResult(), "the result is reached");
    Must(world.DecideUseUnchecked(), "use unchecked is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends");
    const auto active = Active(world.Settings());
    Check(world.condition_written && active && active->condition.revision.sequence == 2, label + ": the revision r000002 was written");
    Check(world.desk->MarkInForce() == RecalibrationMarkState::unchecked, label + ": the mark in force is the one of the revision written");
    Check(world.ConditionReads() == 1, label + ": the condition is read again once, for the composite");
    Check(world.composed.has_value() && world.composed->second == WpdAgentCapturePurpose::calibration_decided, label + ": the composite is made");
    if (!world.composed) return;
    const auto& result = world.composed->first;
    Check(result.kind == WpdAgentV3ResultKind::Composite, label + ": the result is a composite");
    const bool reread = answer == ConditionAnswer::as_is || answer == ConditionAnswer::earlier;
    const auto expected_mark = answer == ConditionAnswer::as_is ? RecalibrationMarkState::unchecked : RecalibrationMarkState::unknown;
    // The row calibration: the line of the revision written when it was read again, else the sentence of the earlier calibration.
    const auto calibration_row = RowText(result, "calibration");
    if (reread) {
        Check(calibration_row == RecalibrationConfirmedText(2, RecalibrationUnverifiedKind::unchecked), label + ": the row calibration is the line of the revision written");
    } else {
        Check(calibration_row == RecalibrationComposedOnEarlierConditionText(2), label + ": the row calibration says that the picture was made with the earlier calibration");
    }
    // The row, the record and the log of a composite made on an unchecked calibration stay, with the mark of the condition it was made with.
    Check(RowText(result, "calibrationMark") == RecalibrationComposedOnUncheckedRow(expected_mark).value_or(std::string{"-"}),
        label + ": the row calibrationMark stays");
    const auto record = world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json";
    Check(Exists(record) && ReadAll(record) == wpd_agent_recalibration_desk_detail::ComposedOnUncheckedRecordText(expected_mark),
        label + ": the record of the drawing's run says " + std::string(RecalibrationMarkStateCode(expected_mark)));
    const auto log = world.LogCopy();
    Check(CountOf(log, "recalibration_decided_composite composed_on_unchecked=1 mark_state=" + std::string(RecalibrationMarkStateCode(expected_mark)) +
              " camera_operations=0") == 1, label + ": the log says the mark of the composite once");
    Check(CountOf(log, "recalibration_decided_composite composed_on_unchecked_record=0") == 0, label + ": the record was written");
    Check(CountOf(log, "recalibration_decided_composite condition_reread=0") == (reread ? 0U : 1U),
        label + (reread ? ": the log does not say that the condition was not read again" : ": the log says once that the condition was not read again"));
    Check(CountOf(log, "recalibration_decided_composite condition_revision_matches=0") == (answer == ConditionAnswer::earlier ? 1U : 0U),
        label + ": the log says that the revision read again is another only when it is");
    // The lines that were added are ASCII words: no path, no hash, no text of an exception.
    for (const auto& line : log) {
        if (!Has(line, "condition_reread") && !Has(line, "condition_revision_matches")) continue;
        Check(std::ranges::all_of(line, [](char c) { return static_cast<unsigned char>(c) < 0x80; }) && !Has(line, ":\\") && !Has(line, "/") &&
            !Has(line, "cannot be read in this scene"), label + ": the line of the log holds ASCII words only");
    }
}

// =========================================================================================================================================
// The window and the agent side by side: what the composite after a decision says about the mark (the reading L7, LOW-2)
// =========================================================================================================================================
// ADR-0050 (b): a composite made on a calibration that is not checked says so, on the screen and in the record. (d): after a decision the
// composite is made with the condition in force then. Two programs do this: the development window (wpd_recalibration_ui.hpp) and the agent's
// desk (wpd_agent_recalibration_desk.hpp). Each scene below leaves the same files in a temporary settings folder and sets down what each of
// the two says about the composite that follows.
//
//  - The agent's side is the desk itself, driven as in SceneDecidedComposite, over the files that the scene leaves (its readers of the mark
//    and of the condition are the product's, over the temporary folder). Two scenes (ScenePreviousRevisionInForce) give the desk's judgement
//    function the inputs that the desk gives it, because the files they need (a checked calibration in force) are not one that the desk's
//    own flow can make.
//  - The window's side is not run: its header holds the window's own types. WindowSays calls the shared functions that the window calls,
//    in the order in which the window calls them (RecalibrationStartDecidedComposite, then ComposeDecidedRecalibrationPair of
//    wpd_recalibration_ui.hpp), over the same files. The few statements that are written out again here are the ones that
//    settings_root_source_tests.cmake (section 6) holds in the window and in this file, so that a change of the window is seen there.
//
// What the files are: the desk's own flow leaves the revision r000001 (a technician's) and the revision r000002 (the calibration that was
// decided, with an unchecked mark). A scene then changes them once, at the first read of the mark after r000002 was written, which is the
// moment at which the desk reads the mark and the window reads it. Both programs read after the change, as they would if it had happened
// before the decision; the gap between the window's two reads (the mark on the UI thread, the condition on its worker) is the reading's
// LOW-1 and is not covered here.
struct MarkSays {
    bool composed{};                           // a composite was made and is shown
    std::optional<std::string> unchecked_row;  // the sentence of the row calibrationMark; none: nothing is said about the mark
    std::string state_code{"-"};               // the code of the state that the row carries; "-": no row
    bool earlier_sentence{};                   // the row calibration says that the picture was made with the earlier calibration

    bool operator==(const MarkSays&) const = default;
};

MarkSays Want(bool composed, std::string_view state, bool earlier = false) {
    MarkSays says;
    says.composed = composed;
    if (state != "-") {
        says.unchecked_row = RecalibrationComposedOnUncheckedRow(RecalibrationMarkState::unchecked);
        says.state_code = std::string(state);
    }
    says.earlier_sentence = earlier;
    return says;
}

// A composite that is shown and says nothing about the mark claims that the calibration was checked (or that it is not ours).
bool ClaimsChecked(const MarkSays& says) { return says.composed && !says.unchecked_row; }

void CheckSays(const std::string& label, const MarkSays& got, const MarkSays& want) {
    Check(got.composed == want.composed, label + ": a composite is " + (want.composed ? "made" : "not made"));
    Check(got.unchecked_row == want.unchecked_row, label + ": the row calibrationMark is " + (want.unchecked_row ? "the shared sentence" : "absent"));
    Check(got.state_code == want.state_code, label + ": the state of the mark that the row carries is " + want.state_code + " (got " + got.state_code + ")");
    Check(got.earlier_sentence == want.earlier_sentence,
        label + (want.earlier_sentence ? ": the row calibration says that the earlier calibration was used" : ": the row calibration does not say that the earlier calibration was used"));
}

// What the window's helpers make of a state (RecalibrationComposeMarkOf of wpd_recalibration_ui.hpp), written out again.
struct WindowComposeMark {
    std::string state_code;
    std::optional<std::string> row;
};
WindowComposeMark WindowComposeMarkOf(RecalibrationMarkState state) {
    WindowComposeMark mark;
    mark.state_code = std::string(a0::phase0::experimental::RecalibrationMarkStateCode(state));
    mark.row = a0::phase0::experimental::RecalibrationComposedOnUncheckedRow(state);
    return mark;
}

// The window after a decision: the mark is read first, at the press (RecalibrationComposeMarkRead, by RecalibrationReadMarkNow, which asks
// ReadRecalibrationMarkFromFolders of the settings folder and of the review root); then the composing reads the condition
// (SelectFixedComposite of the condition file) and makes the composite only when a condition v3 loaded, and says the mark only then.
// `review_root` stands for the window's folder of the earlier records of the calibration. `mark_read` gives the state that was read.
MarkSays WindowSays(const fs::path& settings, const fs::path& review_root, RecalibrationMarkState& mark_read) {
    mark_read = ReadRecalibrationMarkFromFolders(settings, review_root, ps::Hash());
    const std::optional<WindowComposeMark> compose_mark = WindowComposeMarkOf(mark_read);
    const auto selection = m2e::SelectFixedComposite(settings / m2e::kFixedCompositeConditionName, ps::Hash());
    const bool survives_deadline = selection.loaded && std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) != nullptr;
    MarkSays says;
    // The window makes no composite when no condition v3 loaded (ComposeWindowPair skips). The scenes below leave a v3 or nothing at all.
    says.composed = survives_deadline;
    if (survives_deadline && compose_mark && compose_mark->row) {
        says.unchecked_row = *compose_mark->row;
        says.state_code = compose_mark->state_code;
    }
    // The window has no sentence for the earlier calibration: it never composes with a condition that it did not read.
    return says;
}

// The state that the agent's log names for a composite made on an unchecked calibration; "-" when it names none.
std::string LoggedMarkState(const std::vector<std::string>& log) {
    constexpr std::string_view head = "recalibration_decided_composite composed_on_unchecked=1 mark_state=";
    for (const auto& line : log) {
        if (!line.starts_with(head)) continue;
        const std::string_view rest = std::string_view(line).substr(head.size());
        return std::string(rest.substr(0, rest.find(' ')));
    }
    return "-";
}

// The agent after a decision, as the real desk made it in `world`.
MarkSays AgentSays(DeskWorld& world) {
    MarkSays says;
    if (!world.composed) return says;
    const auto& result = world.composed->first;
    says.composed = result.kind == WpdAgentV3ResultKind::Composite;
    const auto row = RowText(result, "calibrationMark");
    if (!row.empty()) {
        says.unchecked_row = row;
        says.state_code = LoggedMarkState(world.LogCopy());
    }
    says.earlier_sentence = RowText(result, "calibration") == RecalibrationComposedOnEarlierConditionText(2);
    return says;
}

// The agent's judgement with the inputs that the desk gives it (StartCompose of the desk, then the compose branch of Advance): the mark that
// its reader gives, the condition that its reader gives (the desk reads it for every decision), the sha of the revision that was written, and the
// sha of the condition that the drawing's shot was taken under.
// `mark_for`: the condition that the mark was read for (the one that the desk keeps with its mark). In the ordinary flow it is the
// condition of the shot (the flow refuses a shot under another condition), so it is that unless a scene says otherwise.
MarkSays AgentSaysByJudgement(const fs::path& settings, const fs::path& earlier_records, bool revision_written, std::string_view written_sha,
    std::string_view shot_sha = {}, std::string_view mark_for = {}) {
    const auto mark_read = ReadRecalibrationMarkFromFolders(settings, earlier_records, ps::Hash());
    std::optional<m2e::LoadedFixedCompositeConditionV3> used;
    try {
        used = Active(settings);
    } catch (...) {
        used.reset();
    }
    const auto decided = wpd_agent_recalibration_desk_detail::DecidedComposeMarkOf(mark_read, revision_written, used, written_sha, shot_sha,
        mark_for.empty() ? shot_sha : mark_for);
    MarkSays says;
    says.composed = true;
    says.unchecked_row = RecalibrationComposedOnUncheckedRow(decided.mark);
    if (says.unchecked_row) says.state_code = std::string(RecalibrationMarkStateCode(decided.mark));
    // The row `calibration` says "the earlier calibration" only after a revision was written and could not be read again (the desk:
    // `!work.condition_reread && work.after_writing`); when nothing was written the flow's own sentence stays.
    says.earlier_sentence = !decided.condition_reread && revision_written;
    return says;
}

// Test data in the scene's own temporary folder: the mark of the profile of the revision in force, and the files of the revisions.
fs::path MarkFileOfRevisionInForce(const fs::path& settings, std::string& profile_sha) {
    const auto active = Active(settings);
    Must(active.has_value(), "a revision is in force");
    profile_sha = active->condition.source.profile_file_sha256;
    const auto name = RecalibrationMarkFileName(profile_sha);
    Must(name.has_value(), "the profile has a SHA-256 for the name of its mark");
    return settings / std::string(kRecalibrationMarkFolderName) / *name;
}
void SetMarkOfRevisionInForce(const fs::path& settings, RecalibrationUnverifiedKind kind) {
    std::string profile_sha;
    const auto file = MarkFileOfRevisionInForce(settings, profile_sha);
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << FormatRecalibrationMark(profile_sha, kind);
    out.close();
    Must(!out.fail(), "the mark was written");
}
void RemoveMarkOfRevisionInForce(const fs::path& settings) {
    std::string profile_sha;
    Must(fs::remove(MarkFileOfRevisionInForce(settings, profile_sha)), "the mark was there");
}
fs::path RevisionFile(const fs::path& settings, std::uint32_t sequence) {
    return settings / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(sequence);
}

struct SideBySideScene {
    std::string name;
    std::function<void(const fs::path&)> change;   // empty: the files stay as the desk left them
    std::optional<RecalibrationMarkState> window_mark;
    MarkSays window;
    MarkSays agent;
    bool never_checked_picture{};                   // neither of the two may show a composite that says nothing about the mark
};

std::vector<SideBySideScene> SideBySideScenes() {
    std::vector<SideBySideScene> scenes;
    // 1. The calibration that was decided is unchecked: both say so, with the state `unchecked`.
    scenes.push_back({"unchecked mark", {}, RecalibrationMarkState::unchecked, Want(true, "unchecked"), Want(true, "unchecked"), false});
    // 2. The mark of the revision in force is `checked`: both make the composite and say nothing.
    scenes.push_back({"checked mark",
        [](const fs::path& settings) { SetMarkOfRevisionInForce(settings, RecalibrationUnverifiedKind::none); },
        RecalibrationMarkState::checked, Want(true, "-"), Want(true, "-"), false});
    // 3. The revision that was written cannot be read (the file is damaged, or the chain has a gap). The window's mark is `unknown`, and it
    // makes no composite (no condition loads, and it never composes with another one). The agent makes the composite with the condition of
    // the shot, says `unknown` and says that the earlier calibration was used. Neither shows a composite that claims a checked calibration.
    scenes.push_back({"revision damaged",
        [](const fs::path& settings) {
            std::ofstream out(RevisionFile(settings, 2), std::ios::binary | std::ios::trunc);
            out << "{";
            out.close();
            Must(!out.fail(), "the revision was damaged");
        },
        RecalibrationMarkState::unknown, Want(false, "-"), Want(true, "unknown", true), true});
    scenes.push_back({"chain with a gap",
        [](const fs::path& settings) { fs::rename(RevisionFile(settings, 2), RevisionFile(settings, 3)); },
        RecalibrationMarkState::unknown, Want(false, "-"), Want(true, "unknown", true), true});
    // 4. A revision was written and there is no record of its mark: `unknown`, which is the side of "unchecked", for both.
    scenes.push_back({"no record of the mark", [](const fs::path& settings) { RemoveMarkOfRevisionInForce(settings); },
        RecalibrationMarkState::unknown, Want(true, "unknown"), Want(true, "unknown"), false});
    // 5. The write is reported but does not hold: the revision in force is the earlier one, which is a technician's (no mark of ours, so the
    // window says nothing). The difference is intended: the agent does not know the mark of a condition that it could not read as the one
    // that was written, so it falls to the cautious side and says `unknown`; the window says the mark of the revision in force.
    scenes.push_back({"write without effect, the earlier revision is a technician's",
        [](const fs::path& settings) { Must(fs::remove(RevisionFile(settings, 2)), "the revision r000002 was there"); },
        RecalibrationMarkState::not_calibrated, Want(true, "-"), Want(true, "unknown"), false});
    return scenes;
}

void RunSideBySide(const SideBySideScene& scene, unsigned run_number) {
    const std::string label = "window and agent, " + scene.name;
    DeskWorld world(run_number, ConditionAnswer::as_is, scene.change);
    Must(world.ToResult(), "the result is reached");
    Must(world.DecideUseUnchecked(), "use unchecked is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends");
    Check(world.condition_written, label + ": the revision r000002 was written");
    Check(static_cast<bool>(scene.change) == world.AfterWriteDone() && world.AfterWriteError().empty(),
        label + ": the files were changed once, after the revision was written, without an error (" + world.AfterWriteError() + ")");
    Check(world.composed.has_value() && world.composed->second == WpdAgentCapturePurpose::calibration_decided, label + ": the agent's composite after the decision came");
    RecalibrationMarkState window_mark = RecalibrationMarkState::not_calibrated;
    const auto window = WindowSays(world.Settings(), world.EarlierRecords(), window_mark);
    const auto agent = AgentSays(world);
    if (scene.window_mark) Check(window_mark == *scene.window_mark, label + ": the mark that the window reads is " + std::string(RecalibrationMarkStateCode(*scene.window_mark)));
    CheckSays(label + ", window", window, scene.window);
    CheckSays(label + ", agent", agent, scene.agent);
    if (scene.never_checked_picture)
        Check(!ClaimsChecked(window) && !ClaimsChecked(agent), label + ": neither the window nor the agent shows a composite that claims a checked calibration");
}

// The decision's write does not hold and the revision in force is a calibration of ours with a mark: the desk's flow leaves r000002 with an
// unchecked mark, and the mark is then set to `checked` for the second round.
//  - The write is reported as written but the revision in force is another (a writer in between): the agent does not know the mark of the
//    condition that it read, so it says `unknown`; the window says the mark of the revision in force (nothing when it is checked). The
//    difference is intended: the agent falls to the cautious side, and neither of them says "checked" about a revision that was not the
//    one the picture was meant to be made with.
//  - The write is refused (nothing was written, the ordinary case: the confirmation's own read-back failed and the desk is told so): the
//    agent keeps the mark that it read, and the two agree.
void ScenePreviousRevisionInForce(unsigned run_number) {
    DeskWorld world(run_number, ConditionAnswer::as_is);
    Must(world.ToResult(), "the result is reached");
    Must(world.DecideUseUnchecked(), "use unchecked is taken");
    Must(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "the flow ends");
    const auto& settings = world.Settings();
    const auto earlier_records = world.EarlierRecords();
    const std::string not_in_force(64, 'f');   // the sha of a revision that was reported written and is not the one in force
    for (const bool checked : {false, true}) {
        if (checked) SetMarkOfRevisionInForce(settings, RecalibrationUnverifiedKind::none);
        const std::string label = std::string("window and agent, the revision in force before the decision is ") + (checked ? "checked" : "unchecked");
        RecalibrationMarkState window_mark = RecalibrationMarkState::not_calibrated;
        const auto window = WindowSays(settings, earlier_records, window_mark);
        Check(window_mark == (checked ? RecalibrationMarkState::checked : RecalibrationMarkState::unchecked), label + ": the mark that the window reads");
        CheckSays(label + ", window", window, checked ? Want(true, "-") : Want(true, "unchecked"));
        // Reported as written, another revision is in force: the intended difference.
        CheckSays(label + ", agent, write reported but another revision in force", AgentSaysByJudgement(settings, earlier_records, true, not_in_force),
            Want(true, "unknown"));
        // Refused, and the revision in force is the one that the shot was taken under (the ordinary refusal): the two agree.
        const auto in_force = Active(settings);
        Must(in_force.has_value(), "a revision is in force");
        CheckSays(label + ", agent, write refused", AgentSaysByJudgement(settings, earlier_records, false, "", in_force->file_sha256), window);
        // Refused, but the revision in force is not the one that the shot was taken under (a revision was placed whose read-back failed, or another
        // tool wrote one): the mark that the desk read belongs to the revision of the shot, so the agent says `unknown`, as it does for a written
        // revision that is not the one in force. The window says the mark of the revision in force. The difference is intended.
        CheckSays(label + ", agent, write refused but the shot was taken under another revision",
            AgentSaysByJudgement(settings, earlier_records, false, "", not_in_force), Want(true, "unknown"));
    }
}

// =========================================================================================================================================
// A pair capture's mark: the window and the agent side by side (the reading 48, M1 and M2; the reading 50, H1 to H3, M-a, M-b and L-a)
// =========================================================================================================================================
// A pair capture pressed in the camera app carries the mark of the calibration of the condition that its composite is made with (ADR-0048,
// using it in the camera app, 4). Two programs do this: the development window (RecalibrationComposeMarkOfWindow of wpd_recalibration_ui.hpp)
// and the agent's boundary over the desk (WpdAgentRecalibrationOver::MarkPairJob, which gives the job of the pair capture its mark at the
// press). The condition of the composite is the one that the live session draws with; the session gives its SHA-256 to the boundary at the
// press (the second argument of mark_pair_job), and the scenes below give it the same way.
//
//  - The window reads the mark once per revision in force, where its session reads the condition (RecalibrationRefreshUncheckedMark), and says
//    the state it holds only while it was read for the condition that its session reads now (the `mark_sha` that it keeps); with no condition
//    v3 it says no mark at all.
//  - The agent's desk keeps the condition that its mark was read for together with the mark, and a mark is that condition's only when the
//    revision in force was known to be that condition when it was read (RefreshMarkOfSession reads the revision in force first). A pair
//    capture takes the mark that the desk holds for the session's condition with no read at all; for another condition it reads the revision
//    in force once, and the mark when that revision is the session's. When the revision in force is another one (a tool wrote it after the
//    session read its condition), or the settings cannot be read or refuse, the mark is `unknown`, on the side of "unchecked": the mark of the
//    condition that the composite is made with was never read, and neither the mark of an earlier condition nor the condition that the session
//    last gave to `calibration` is a reason to say it.
//  - Where the two differ, the agent is the cautious one, and the scenes name each such case: a tool wrote a revision while Live ran and nothing
//    asked or pressed before (the window kept the mark that it read at its session start; the agent does not know that mark was read for the
//    revision in force then), and the settings cannot be read at the first press after Live was restarted (the window read them at the start).
//    The agent never says a mark that was not read for the condition that the composite is made with.
//  - The window's side is not run: its header holds the window's own types. WindowSession below writes the functions out again, in the
//    window's own names and statements, and settings_root_source_tests.cmake (section 6) holds those statements of the window and of this
//    file, each exactly once in each, so that a change of either is seen there.
//  - The settings are a stand-in (StandInSettings): which revision is in force, the mark of each revision, and whether the reader of the
//    condition answers, answers nothing or throws. No file is read or written.
struct StandInSettings {
    std::string in_force;                                           // the SHA-256 of the revision in force
    std::map<std::string, RecalibrationMarkState> marks;           // the mark that each revision has
    bool readable{true};                                            // false: the reader of the condition in force answers nothing
    bool throws{};                                                  // true: the reader of the condition in force throws
    [[nodiscard]] RecalibrationMarkState MarkOfRevisionInForce() const {
        const auto found = marks.find(in_force);
        return found == marks.end() ? RecalibrationMarkState::unknown : found->second;
    }
};

// The agent's side: the boundary over the desk, with the stand-in settings under its readers (the same wiring as the rows scenes).
class PairAgent {
public:
    PairAgent(const StandInSettings& settings, const m2e::LoadedFixedCompositeConditionV3& model) : settings_(settings), model_(model) {
        WpdAgentRecalibrationBoundaries b;
        b.job_sink = [](const rs::RecordRun&) -> std::unique_ptr<RecalibrationRecordSink> { throw std::logic_error("no job starts in these scenes"); };
        b.confirm_sink = [](const rs::RecordRun&, const std::string&) -> std::unique_ptr<RecalibrationConfirmSink> {
            throw std::logic_error("no confirmation starts in these scenes");
        };
        b.read_mark = [this] {
            ++mark_reads_;
            return settings_.MarkOfRevisionInForce();
        };
        b.read_condition = [this]() -> std::optional<m2e::LoadedFixedCompositeConditionV3> {
            ++condition_reads_;
            if (settings_.throws) throw std::runtime_error("the reader of the condition refuses in this scene");
            if (!settings_.readable) return std::nullopt;
            auto loaded = model_;
            loaded.file_sha256 = settings_.in_force;
            return loaded;
        };
        b.compose_pair = [](const WpdAgentCalibrationShot&, const std::optional<m2e::LoadedFixedCompositeConditionV3>&,
                             WpdAgentStillClock::time_point, std::optional<WpdAgentV3SeamView>&,
                             std::optional<WpdAgentRemakeBasis>&) -> WpdAgentV3Result {
            throw std::logic_error("no composite is made in these scenes");
        };
        b.settings_read_folder = fs::path("unread-settings-folder");
        b.hash = [](const std::vector<unsigned char>&) -> std::string { throw std::logic_error("nothing is hashed in these scenes"); };
        b.lifetime_permits = [] { return true; };
        b.utc_now = [] { return std::string(kMeasuredAt); };
        b.seed = [] { return std::uint64_t{41}; };
        b.log = [this](std::string_view line) { log_.emplace_back(line); };
        boundary_ = MakeWpdAgentRecalibrationOver(std::move(b));
    }
    // A question of `calibration`: the session gives the condition that its live session reads (what makes the boundary read the mark for it, on
    // its own, when that is not the condition it saw last).
    void Ask(const std::string& session_condition_sha256) {
        WpdAgentRecalibrationSessionFacts facts;
        facts.condition_sha256 = session_condition_sha256;
        (void)boundary_.state(facts);
    }
    // A pair capture pressed, with the condition that the live session draws it with: the job that the boundary gives back is run on a made-up
    // composite, and what it says about the mark is read from the result (the row) and the log (the state's code), as the screen and the log would.
    [[nodiscard]] MarkSays Press(const std::string& session_condition_sha256) {
        log_.clear();
        WpdAgentStillCaptureJob job;
        job.run = [](CameraHoldSession&, WpdAgentStillCaptureControl&) {
            WpdAgentStillCaptureCompletion completion;
            completion.result.kind = WpdAgentV3ResultKind::Composite;
            return completion;
        };
        job.finish = [](const WpdAgentStillCaptureCompletion&) {};
        auto marked = boundary_.mark_pair_job(std::move(job), session_condition_sha256);
        Must(static_cast<bool>(marked.run) && static_cast<bool>(marked.finish), "the job keeps its run and its finish");
        CameraHoldSession holds;
        WpdAgentStillCaptureControl control;
        const auto completion = marked.run(holds, control);
        marked.finish(completion);
        MarkSays says;
        says.composed = completion.result.kind == WpdAgentV3ResultKind::Composite;
        const auto row = RowText(completion.result, "calibrationMark");
        if (!row.empty()) {
            says.unchecked_row = row;
            says.state_code = LoggedPairMarkState();
        }
        return says;
    }
    [[nodiscard]] int MarkReads() const { return mark_reads_; }
    [[nodiscard]] int ConditionReads() const { return condition_reads_; }

private:
    // The state that the log names for a pair composite made on an unchecked calibration ("pair_composed_on_unchecked=1 mark_state=<code>").
    [[nodiscard]] std::string LoggedPairMarkState() const {
        constexpr std::string_view head = "pair_composed_on_unchecked=1 mark_state=";
        for (const auto& line : log_)
            if (line.starts_with(head)) return line.substr(head.size());
        return "-";
    }
    const StandInSettings& settings_;
    const m2e::LoadedFixedCompositeConditionV3& model_;
    WpdAgentRecalibrationBoundary boundary_;
    std::vector<std::string> log_;
    int mark_reads_{};
    int condition_reads_{};
};

// The window's side: what its session keeps (`fixed_source.loaded_v3`, `recal_ui.mark_sha` and `mark_state`) and the functions that use it,
// written out again from wpd_recalibration_ui.hpp in its names: RecalibrationRefreshUncheckedMark and RecalibrationComposeMarkOfWindow word for
// word, RecalibrationReadMarkNow, whose reads the stand-in settings answer (and count), and RecalibrationComposeMarkOf, which is the window's
// function of that name and calls the one that this file already holds in the window's words (WindowComposeMarkOf), so that its statements
// are written once.
struct WindowSession {
    struct Loaded {
        std::string file_sha256;
    };
    struct FixedSource {
        std::optional<Loaded> loaded_v3;
    } fixed_source;
    struct RecalUi {
        std::string mark_sha;
        RecalibrationMarkState mark_state{RecalibrationMarkState::not_calibrated};
    } recal_ui;
    const StandInSettings* settings{};
    int mark_reads{};

    // A session start (LoadFixedSource, then ApplyCalibrationTexts): the condition is read, and the mark once per revision in force.
    // `condition_read` false: the session read no condition v3 (an unreadable one, or none).
    void SessionStarts(const StandInSettings& stand_in, bool condition_read = true) {
        settings = &stand_in;
        fixed_source.loaded_v3.reset();
        if (condition_read && !stand_in.in_force.empty()) fixed_source.loaded_v3 = Loaded{stand_in.in_force};
        RecalibrationRefreshUncheckedMark();
    }
    RecalibrationMarkState RecalibrationReadMarkNow() {
        ++mark_reads;
        return settings->MarkOfRevisionInForce();
    }
    void RecalibrationRefreshUncheckedMark() {
        auto& r = recal_ui;
        if (!fixed_source.loaded_v3) {
            r.mark_sha.clear();
            r.mark_state = RecalibrationMarkState::not_calibrated;
            return;
        }
        const auto& sha = fixed_source.loaded_v3->file_sha256;
        if (sha == r.mark_sha) return;
        r.mark_sha = sha;
        r.mark_state = RecalibrationReadMarkNow();
    }
    static WindowComposeMark RecalibrationComposeMarkOf(RecalibrationMarkState state) { return WindowComposeMarkOf(state); }
    [[nodiscard]] std::optional<WindowComposeMark> RecalibrationComposeMarkOfWindow() const {
        if (!fixed_source.loaded_v3) return std::nullopt;
        return RecalibrationComposeMarkOf(recal_ui.mark_sha == fixed_source.loaded_v3->file_sha256 ? recal_ui.mark_state :
            a0::phase0::experimental::RecalibrationMarkState::unknown);
    }
    // A pair capture pressed: what its composite says about the mark (nothing when no mark is given).
    [[nodiscard]] MarkSays PairPress() const {
        MarkSays says;
        says.composed = true;
        const auto mark = RecalibrationComposeMarkOfWindow();
        if (mark && mark->row) {
            says.unchecked_row = *mark->row;
            says.state_code = mark->state_code;
        }
        return says;
    }
};

// What a pair capture says for a mark: the shared sentence and the state's code on the side of "unchecked", nothing otherwise.
MarkSays SaysOf(RecalibrationMarkState mark) {
    return RecalibrationComposedOnUncheckedRow(mark) ? Want(true, RecalibrationMarkStateCode(mark)) : Want(true, "-");
}

// The window and the agent over the same stand-in settings. The live session's condition is the one that the window's session read: the
// window and the agent are told the same thing at each start of Live.
class PairWorld {
public:
    PairWorld(const m2e::LoadedFixedCompositeConditionV3& model, std::string in_force, std::map<std::string, RecalibrationMarkState> marks)
        : settings_{std::move(in_force), std::move(marks)}, agent_(settings_, model), agent_reads_at_start_(agent_.MarkReads()) {}
    PairWorld(const PairWorld&) = delete;
    PairWorld& operator=(const PairWorld&) = delete;

    [[nodiscard]] StandInSettings& Settings() { return settings_; }
    // The reader of the condition in force answers nothing (or throws), and answers again.
    void SettingsUnreadable(bool refuses) {
        if (refuses) settings_.throws = true;
        else settings_.readable = false;
    }
    void SettingsReadable() {
        settings_.throws = false;
        settings_.readable = true;
    }
    // Live starts (again): the window reads the condition and its mark; the live session's condition is what it read.
    void LiveStarts(bool condition_read = true) {
        window_.SessionStarts(settings_, condition_read);
        session_ = window_.fixed_source.loaded_v3 ? window_.fixed_source.loaded_v3->file_sha256 : std::string{};
    }
    void Ask() { agent_.Ask(session_); }
    [[nodiscard]] MarkSays WindowPress() const { return window_.PairPress(); }
    [[nodiscard]] MarkSays AgentPress() { return agent_.Press(session_); }
    // The reads of the agent since it was made (the desk reads the mark once when it is made, for no condition: that read is not counted).
    [[nodiscard]] int AgentMarkReads() const { return agent_.MarkReads() - agent_reads_at_start_; }
    [[nodiscard]] int AgentConditionReads() const { return agent_.ConditionReads(); }
    [[nodiscard]] int WindowMarkReads() const { return window_.mark_reads; }

private:
    StandInSettings settings_;
    PairAgent agent_;
    WindowSession window_;
    std::string session_;
    int agent_reads_at_start_{};
};

// Both press a pair capture; each is checked against what it should say, and when those are the same, against each other. The answer is the
// agent's.
MarkSays ExpectPress(const std::string& label, PairWorld& world, const MarkSays& window_says, const MarkSays& agent_says) {
    const auto from_window = world.WindowPress();
    const auto from_agent = world.AgentPress();
    CheckSays(label + ", window", from_window, window_says);
    CheckSays(label + ", agent", from_agent, agent_says);
    if (window_says == agent_says) CheckSays(label + ", agent against window", from_agent, from_window);
    return from_agent;
}

void ScenePairMarkWindowAndAgent(unsigned) {
    const Sandbox sandbox("pair-mark");
    const auto settings = MakeSettingsIn(sandbox.Settings());
    const auto model = Active(settings);
    Must(model.has_value(), "the settings hold a revision (a model for the stand-in's condition)");
    using M = RecalibrationMarkState;
    const std::string a(64, 'a'), b(64, 'b');
    const auto code = [](M mark) { return std::string(RecalibrationMarkStateCode(mark)); };

    // (a) The ordinary use: Live is not restarted and no other tool wrote. The window and the agent say the mark that was read for the condition
    // that Live was started with, whether `calibration` was asked or not. The condition and its mark are read once (as the window reads them at
    // its session start), and a second press reads nothing at all (the reading 50, M-a).
    for (const auto mark : {M::unchecked, M::checked, M::unknown, M::line_not_met, M::not_calibrated})
        for (const bool asked : {false, true}) {
            const std::string label = "pair capture, unchanged, " + code(mark) + (asked ? ", calibration asked" : ", calibration never asked");
            PairWorld world(*model, a, {{a, mark}});
            world.LiveStarts();
            if (asked) world.Ask();
            (void)ExpectPress(label, world, SaysOf(mark), SaysOf(mark));
            (void)ExpectPress(label + ", second press", world, SaysOf(mark), SaysOf(mark));
            Check(world.AgentMarkReads() == 1 && world.AgentConditionReads() == 1 && world.WindowMarkReads() == 1,
                label + ": the condition and its mark were read once (the window's one read), and no press reads them again");
        }

    // (b) Live was started again under another revision, with the agent not asked since (the press reads the revision in force once, and the
    // mark for it, as the window does at its session start), or asked after the restart (the question does, and the press reads nothing).
    const std::array<std::pair<M, M>, 5> changes{{{M::unchecked, M::checked}, {M::checked, M::unchecked}, {M::checked, M::unknown},
        {M::unknown, M::checked}, {M::line_not_met, M::not_calibrated}}};
    for (const auto& [before, after] : changes)
        for (const bool asked : {false, true}) {
            const std::string label = "pair capture, Live restarted under another revision (" + code(before) + " to " + code(after) +
                (asked ? "), calibration asked after the restart" : "), calibration not asked");
            PairWorld world(*model, a, {{a, before}, {b, after}});
            world.LiveStarts();
            world.Ask();
            world.Settings().in_force = b;
            world.LiveStarts();
            if (asked) world.Ask();
            (void)ExpectPress(label, world, SaysOf(after), SaysOf(after));
            (void)ExpectPress(label + ", second press", world, SaysOf(after), SaysOf(after));
            Check(world.AgentMarkReads() == 2 && world.AgentConditionReads() == 2 && world.WindowMarkReads() == 2,
                label + ": each condition and its mark were read once, as the window reads them, and no press reads them again");
        }

    // (c) Another tool wrote a revision B while Live runs under A (Live is not restarted): the composite is made with A, so the mark is A's. The
    // window says the mark that it read at its session start. The agent says it when it read A's mark while A was the revision in force (asked
    // or pressed before the write). Otherwise it cannot tell that the mark that it would read is A's (the revision in force is B), and says
    // `unknown`, on the side of "unchecked": the cautious difference. It never reads B's mark for A's composite, and never says "checked" then.
    enum class Before { nothing, asked, pressed, asked_after_the_write };
    const std::array<std::pair<M, M>, 3> written_by_another{{{M::unchecked, M::checked}, {M::checked, M::unchecked}, {M::checked, M::checked}}};
    for (const auto& [mark_a, mark_b] : written_by_another)
        for (const auto before : {Before::nothing, Before::asked, Before::pressed, Before::asked_after_the_write}) {
            const char* when = before == Before::nothing ? "nothing before" : before == Before::asked ? "asked before" :
                before == Before::pressed ? "pressed before" : "asked after the write";
            const std::string label = "pair capture, another tool wrote a revision while Live ran (" + code(mark_a) + ", then " + code(mark_b) +
                "), " + when;
            PairWorld world(*model, a, {{a, mark_a}, {b, mark_b}});
            world.LiveStarts();
            if (before == Before::asked) world.Ask();
            if (before == Before::pressed) (void)world.AgentPress();
            world.Settings().in_force = b;
            if (before == Before::asked_after_the_write) world.Ask();
            const auto reads = world.AgentMarkReads();
            const bool read_for_a = before == Before::asked || before == Before::pressed;
            const auto from_agent = ExpectPress(label, world, SaysOf(mark_a), read_for_a ? SaysOf(mark_a) : SaysOf(M::unknown));
            if (!read_for_a) Check(!ClaimsChecked(from_agent), label + ": a mark that was not read for A is never said as checked");
            Check(world.AgentMarkReads() == reads, label + ": no mark is read for A's composite after the write (B's mark is not A's)");
        }

    // (d) Live was started again under B, nothing asked since, and the settings cannot be read at the press (the reader answers nothing, or
    // refuses). The window read B's mark at the restart. The agent cannot tell that the revision in force is the session's, so it says `unknown`
    // (the cautious difference; the earlier condition's mark is not said: the reading 50, H2) and reads no mark. When the settings can be read
    // at the next press, the revision in force is the session's, its mark is read once and kept, and the two agree.
    const std::array<std::pair<M, M>, 2> restarted{{{M::checked, M::unchecked}, {M::unchecked, M::checked}}};
    for (const bool refuses : {false, true})
        for (const auto& [before, after] : restarted) {
            const std::string label = std::string("pair capture, Live restarted (") + code(before) + " to " + code(after) + "), nothing asked, " +
                (refuses ? "the reader of the condition refuses" : "the settings cannot be read");
            PairWorld world(*model, a, {{a, before}, {b, after}});
            world.LiveStarts();
            world.Ask();
            world.Settings().in_force = b;
            world.LiveStarts();
            world.SettingsUnreadable(refuses);
            const auto reads = world.AgentMarkReads();
            const auto from_agent = ExpectPress(label, world, SaysOf(after), SaysOf(M::unknown));
            Check(!ClaimsChecked(from_agent), label + ": a mark that was not read for the condition is never said as checked");
            Check(world.AgentMarkReads() == reads, label + ": no mark is read when the revision in force cannot be told");
            world.SettingsReadable();
            (void)ExpectPress(label + ", read at the next press", world, SaysOf(after), SaysOf(after));
            Check(world.AgentMarkReads() == reads + 1,
                label + ": the mark of the revision in force, which is the session's, was read once, at the next press");
            (void)ExpectPress(label + ", read at the next press, second press", world, SaysOf(after), SaysOf(after));
            Check(world.AgentMarkReads() == reads + 1, label + ": and no press reads it again");
        }

    // (e) The settings cannot be read at the press (the reader answers nothing, or refuses), and Live was not restarted. The window has no such
    // moment: its condition is the one that its session read. The agent says the mark that it read for the session's condition when it read it
    // before (that mark is the condition's, and nothing is read at the press). When it never read it, it cannot tell and says `unknown`, on the
    // side of "unchecked": the cautious difference, as in (d). A question that could not read it either leaves it so until the settings can be read.
    for (const auto mark : {M::checked, M::unchecked})
        for (const bool refuses : {false, true}) {
            const std::string label = "pair capture, " + std::string(refuses ? "the reader refuses, " : "settings unreadable, ") + code(mark);
            {
                PairWorld world(*model, a, {{a, mark}});
                world.LiveStarts();
                world.Ask();
                world.SettingsUnreadable(refuses);
                const auto condition_reads = world.AgentConditionReads();
                (void)ExpectPress(label + ", the session gave the condition", world, SaysOf(mark), SaysOf(mark));
                Check(world.AgentConditionReads() == condition_reads,
                    label + ": the mark that was read for the session's condition stands, and the settings are not read at the press");
            }
            {
                PairWorld world(*model, a, {{a, mark}});
                world.LiveStarts();
                world.SettingsUnreadable(refuses);
                (void)ExpectPress(label + ", the session never gave it (the agent cannot tell, the cautious side)", world, SaysOf(mark),
                    SaysOf(M::unknown));
                Check(world.AgentMarkReads() == 0, label + ": no mark was read");
            }
            {
                PairWorld world(*model, a, {{a, mark}});
                world.LiveStarts();
                world.SettingsUnreadable(refuses);
                world.Ask();
                (void)ExpectPress(label + ", asked while it could not be read", world, SaysOf(mark), SaysOf(M::unknown));
                world.SettingsReadable();
                (void)ExpectPress(label + ", asked while it could not be read, readable at the press", world, SaysOf(mark), SaysOf(mark));
                Check(world.AgentMarkReads() == 1, label + ": the mark was read once, when the revision in force could be told to be the session's");
            }
        }

    // (f) The live session has no condition v3 (it read none, or an unreadable one, although the settings hold a revision; or no revision is
    // there): the window gives no mark, and the agent is told no condition and gives its job none (the job is returned as it was). Nothing is read.
    for (const bool settings_hold_one : {false, true}) {
        const std::string label = std::string("pair capture, the session has no condition v3, ") +
            (settings_hold_one ? "the settings hold a revision" : "the settings hold none");
        PairWorld world(*model, settings_hold_one ? a : std::string{}, {{a, M::unchecked}});
        world.LiveStarts(false);
        world.Ask();
        (void)ExpectPress(label, world, Want(true, "-"), Want(true, "-"));
        Check(world.AgentMarkReads() == 0 && world.AgentConditionReads() == 0 && world.WindowMarkReads() == 0, label + ": nothing is read");
    }
}

// The desk keeps the condition that its mark was read for, together with the mark (M2), and says whether the mark that a pair capture takes is
// the mark of the condition that the session draws with (the reading 50, M-a and M-b). After a revision was written the mark is that revision's
// and the desk says so, whatever the session has read. A pair capture pressed before Live restarted under the written revision is made with
// the session's earlier condition, whose mark the desk did not read: `unknown`. In the product the calibration holds Live from the write to
// the restart, so no pair capture is pressed in between; the desk is asked all the same, and answers on the cautious side.
void SceneDeskKeepsTheConditionOfItsMark(unsigned first_run_number) {
    using Says = std::optional<RecalibrationMarkState>;
    {
        DeskWorld world(first_run_number, ConditionAnswer::as_is);
        const std::string session_before = world.facts.flow.condition_sha256;
        Check(!session_before.empty() && world.desk->MarkConditionSha256() == session_before,
            "desk keeps the condition: from the first facts the mark is for the condition that the session read");
        // An ordinary press: the mark that is held is the session's, so it is taken with no read at all, each time.
        const auto reads_ordinary = world.MarkReads();
        const auto conditions_ordinary = world.ConditionReads();
        const auto first_press = world.desk->MarkForPair(session_before);
        const auto second_press = world.desk->MarkForPair(session_before);
        Check(first_press == Says{world.desk->MarkInForce()} && second_press == first_press,
            "desk keeps the condition: a pair capture takes the mark that is held for the session's condition");
        Check(world.MarkReads() == reads_ordinary && world.ConditionReads() == conditions_ordinary,
            "desk keeps the condition: and reads neither the mark nor the settings for it, at any press");
        Check(world.desk->MarkForPair("") == std::nullopt, "desk keeps the condition: no condition v3 drawn gives no mark");
        Must(world.ToResult(), "the result is reached");
        Must(world.DecideUseUnchecked(), "use unchecked is taken");
        Must(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "the flow ends");
        const auto active = Active(world.Settings());
        Check(world.condition_written && active && active->condition.revision.sequence == 2, "desk keeps the condition: the revision r000002 was written");
        if (!active) return;
        Check(active->file_sha256 != session_before, "desk keeps the condition: the revision written is not the one the session had read");
        Check(world.facts.flow.condition_sha256 == session_before, "desk keeps the condition: the session has not read the new revision yet (Live has not started again)");
        Check(world.desk->MarkInForce() == RecalibrationMarkState::unchecked && world.desk->MarkConditionSha256() == active->file_sha256,
            "desk keeps the condition: after the write the mark is the written revision's, and the desk says which revision it is for");
        // A pair capture pressed now is made with the session's condition, which is not the written revision: the mark held is not its mark.
        const auto reads = world.MarkReads();
        Check(world.desk->MarkForPair(session_before) == Says{RecalibrationMarkState::unknown},
            "desk keeps the condition: a pair capture pressed before the session reads the new revision says unknown (the mark held is the written revision's, not the session's)");
        Check(world.MarkReads() == reads, "desk keeps the condition: no mark was read for it");
        Check(world.desk->MarkConditionSha256() == active->file_sha256 && world.desk->MarkInForce() == RecalibrationMarkState::unchecked,
            "desk keeps the condition: the pair capture left the pair of the mark and its condition as it was");
        // Live starts again under the written revision and the session reads it. The mark held is already that revision's, read when it was
        // written: the refresh for the session reads nothing, and a pair capture takes the mark with no read.
        const auto conditions = world.ConditionReads();
        world.desk->RefreshMarkOfSession(active->file_sha256);
        Check(world.MarkReads() == reads && world.ConditionReads() == conditions && world.desk->MarkConditionSha256() == active->file_sha256,
            "desk keeps the condition: when the session reads the revision that was written, nothing is read again");
        Check(world.desk->MarkForPair(active->file_sha256) == Says{RecalibrationMarkState::unchecked} && world.MarkReads() == reads &&
                world.ConditionReads() == conditions,
            "desk keeps the condition: a pair capture under the written revision carries its mark with no read");
    }
    {
        // The revision in force is the session's, not the one that was written (the reader answers the earlier revision, which is the condition
        // that the session read): the mark is read for it, once, and kept with it; a second press reads nothing.
        DeskWorld world(first_run_number + 10, ConditionAnswer::earlier);
        Must(world.ToResult(), "the result is reached (the earlier revision is in force for the reader)");
        Must(world.DecideUseUnchecked(), "use unchecked is taken");
        Must(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "the flow ends");
        const auto written = Active(world.Settings());
        Must(written.has_value() && world.Earlier().has_value(), "the revisions are there");
        Check(world.desk->MarkConditionSha256() == written->file_sha256, "desk reads again: after the write the mark is the written revision's");
        const auto reads = world.MarkReads();
        Check(world.desk->MarkForPair(world.facts.flow.condition_sha256).has_value(),
            "desk reads again: the session's condition is the revision in force for the reader, so a mark is given");
        Check(world.MarkReads() == reads + 1 && world.desk->MarkConditionSha256() == world.Earlier()->file_sha256,
            "desk reads again: the mark held is another revision's, so the mark is read again, once, and kept with the session's condition");
        const auto conditions = world.ConditionReads();
        (void)world.desk->MarkForPair(world.facts.flow.condition_sha256);
        Check(world.MarkReads() == reads + 1 && world.ConditionReads() == conditions, "desk reads again: a second press reads nothing");
    }
    {
        // The settings cannot be read: the mark that the desk read for the session's condition stands (nothing is read for it), and every other
        // condition is `unknown`.
        DeskWorld world(first_run_number + 20, ConditionAnswer::empty);
        const auto held = world.desk->MarkInForce();
        const auto reads = world.MarkReads();
        const auto conditions = world.ConditionReads();
        Check(world.desk->MarkForPair(world.facts.flow.condition_sha256) == Says{held}, "desk, settings unreadable: the mark was read for the session's condition, so it stands");
        Check(world.ConditionReads() == conditions, "desk, settings unreadable: and the settings are not read for it");
        Check(world.desk->MarkForPair(std::string(64, '9')) == Says{RecalibrationMarkState::unknown},
            "desk, settings unreadable: the session gave another condition than the mark was read for: unknown");
        Check(world.desk->MarkForPair("") == std::nullopt, "desk, settings unreadable: no condition is drawn: no mark");
        Check(world.MarkReads() == reads, "desk, settings unreadable: nothing was read again (there is no revision to read it for)");
        // A condition of the session that could not be checked against the revision in force is kept by name with `unknown`: no mark was read
        // for it, and a pair capture under it asks the settings again.
        const std::string other(64, '9');
        world.desk->RefreshMarkOfSession(other);
        Check(world.desk->MarkInForce() == RecalibrationMarkState::unknown && world.desk->MarkConditionSha256() == other && world.MarkReads() == reads,
            "desk, settings unreadable: a condition of the session that cannot be checked is kept by name with `unknown`, and no mark is read");
        const auto before_press = world.ConditionReads();
        Check(world.desk->MarkForPair(other) == Says{RecalibrationMarkState::unknown} && world.ConditionReads() == before_press + 1,
            "desk, settings unreadable: a pair capture under it asks the settings again, and says unknown");
    }
    {
        // Another tool wrote a revision since the session read its condition (the reader answers the revision in force, which is not the
        // session's): the refresh for the session keeps the session's condition by name with `unknown` and reads no mark (M-b). When the session
        // reads the revision in force later, the mark is read for it, once.
        DeskWorld world(first_run_number + 30, ConditionAnswer::as_is);
        const std::string session = world.facts.flow.condition_sha256;
        const std::string other(64, '9');
        const auto reads = world.MarkReads();
        world.desk->RefreshMarkOfSession(other);
        Check(world.MarkReads() == reads && world.desk->MarkInForce() == RecalibrationMarkState::unknown && world.desk->MarkConditionSha256() == other,
            "desk checks the revision in force: a condition that is not the revision in force is kept by name with `unknown`, and no mark is read");
        Check(world.desk->MarkForPair(other) == Says{RecalibrationMarkState::unknown},
            "desk checks the revision in force: and a pair capture under that condition says unknown");
        world.desk->RefreshMarkOfSession(session);
        Check(world.MarkReads() == reads + 1 && world.desk->MarkConditionSha256() == session,
            "desk checks the revision in force: the condition that is the revision in force has its mark read, once");
        Check(world.desk->MarkForPair(session) == Says{world.desk->MarkInForce()} && world.MarkReads() == reads + 1,
            "desk checks the revision in force: and a pair capture under it takes that mark with no read");
    }
}

// =========================================================================================================================================
// MEDIUM-1: the state of the session while the calibration holds the cameras
// =========================================================================================================================================
const std::vector<std::string> kAliases{"CAM-A", "CAM-B"};
const std::string kRegistration(64, 'a');

// The live side of the stage 2 session (the fakes of agent_stage3_session_tests.cpp, with no focus camera).
struct FakeFocusCamera {
    explicit FakeFocusCamera(std::string name) : alias(std::move(name)) {}
    std::string alias;
    std::mutex mutex;
    std::uint64_t frames{};
    DWORD focus_mode{};
    WpdProductLiveGate gate;
    ProductLiveFocusTurn turn{gate};
    ProductLiveFocusTurn& FocusTurn() { return turn; }
};

struct FakeLive {
    std::vector<FakeFocusCamera*> focus_cameras;
    bool focus_visible_when_stopped{};
    WpdAgentCameraState camera{WpdAgentCameraState::Stopped};
    WpdAgentV2Placement placement;
    bool start_allowed{true};
};

class FakeStage2 final {
public:
    explicit FakeStage2(FakeLive& live) : live_(live) {}
    std::vector<std::string> RegisteredAliases() { return kAliases; }
    std::vector<WpdAgentV2StepSizeText> StepSizes() {
        return {{WpdAgentV2StepSize::Fine, "4 px"}, {WpdAgentV2StepSize::Coarse, "12 px"}, {WpdAgentV2StepSize::Pixel, "1 px"}};
    }
    std::variant<WpdAgentV2StatePayload, WpdAgentV2Rejection> State() {
        WpdAgentV2StatePayload state;
        for (const auto& alias : kAliases) {
            WpdAgentCameraStatus camera;
            camera.alias = alias;
            camera.state = live_.camera;
            state.cameras.push_back(camera);
            state.level.push_back({alias, "カメラ", WpdAgentV2LevelMark::None, "水準器"});
        }
        const bool running = live_.camera == WpdAgentCameraState::Live;
        state.presses = {{WpdAgentV2Press::StartLive, live_.start_allowed, live_.start_allowed ? "" : "ライブを開始できません"},
            {WpdAgentV2Press::StopLive, running, running ? "" : "ライブは止まっています"},
            {WpdAgentV2Press::StepPosition, running, running ? "" : "ライブは止まっています"}};
        state.composite.rows = {{"unconfirmed", "未確認"}};
        state.placement = live_.placement;
        state.step_cameras = {{"CAM-B", "右の映像"}};
        return state;
    }
    bool Press(const WpdAgentV2Request&) { return false; }
    std::variant<WpdAgentFramePayload, WpdAgentV2Rejection> Frame(const std::string&) { return WpdAgentV2Rejection::LiveViewFrameUnavailable; }
    std::variant<WpdAgentV2CompositeFramePayload, WpdAgentV2Rejection> CompositeFrame() { return WpdAgentV2Rejection::CompositeFrameUnavailable; }
    void Tick() {}
    void RequestStop() {}
    void StopAndClose() {}
    template<class Visit>
    bool VisitRunningCameras(Visit&& visit) {
        if (live_.camera != WpdAgentCameraState::Live && !live_.focus_visible_when_stopped) return false;
        for (std::size_t index = 0; index < live_.focus_cameras.size(); ++index) visit(index, *live_.focus_cameras[index]);
        return true;
    }
    template<class Visit>
    bool VisitPresentCameras(Visit&& visit) {
        for (std::size_t index = 0; index < live_.focus_cameras.size(); ++index) visit(index, *live_.focus_cameras[index]);
        return !live_.focus_cameras.empty();
    }

    FakeLive& live_;
};

using Session = WpdCameraAgentV3Session<FakeStage2>;

// The stages of the flow, as the session sees them: whether the flow holds the cameras' place, and whether it composes.
enum class FlowStage { idle, computing, result, committing, composing };

const char* StageName(FlowStage stage) {
    switch (stage) {
    case FlowStage::idle: return "idle";
    case FlowStage::computing: return "computing";
    case FlowStage::result: return "result";
    case FlowStage::committing: return "committing";
    case FlowStage::composing: return "composing";
    }
    return "?";
}

// A boundary of the recalibration that answers as the desk does in `stage`: the cameras' place is held in every stage but idle, and every
// press of another kind is refused with the calibration's code and sentence.
struct HoldingProbe {
    FlowStage stage{FlowStage::idle};

    WpdAgentRecalibrationBoundary Boundary() {
        WpdAgentRecalibrationBoundary boundary;
        boundary.state = [](const WpdAgentRecalibrationSessionFacts&) { return WpdAgentV3Calibration{}; };
        boundary.press = [](const WpdAgentV3Request&, const WpdAgentRecalibrationSessionFacts&, const WpdAgentRecalibrationBeginShot&) {
            return WpdAgentRecalibrationPressEnd{Code::SeenSerialChanged, false};
        };
        boundary.shot_ended = [](WpdAgentCalibrationShot, std::vector<WpdAgentV3Row>, const WpdAgentRecalibrationSessionFacts&) { return false; };
        boundary.advancing = [] { return false; };
        boundary.advance = [](const WpdAgentRecalibrationSessionFacts&) { return WpdAgentRecalibrationAdvance{}; };
        boundary.other_press = [this](WpdAgentRecalibrationPressKind kind) -> std::optional<WpdAgentRecalibrationRefusal> {
            if (stage == FlowStage::idle || kind == WpdAgentRecalibrationPressKind::stop_live) return std::nullopt;
            return WpdAgentRecalibrationRefusal{Code::CaptureRunning, RecalibrationPressRefusalText("calibrating").value_or(std::string{})};
        };
        boundary.holds_live = [this] { return stage != FlowStage::idle; };
        boundary.composing = [this] { return stage == FlowStage::composing; };
        boundary.mark_pair_job = [](WpdAgentStillCaptureJob job, std::string_view) { return job; };
        boundary.stop = [] {};
        boundary.wait = [] {};
        return boundary;
    }
};

// What the holds are when the state is asked for.
enum class HoldsAre { none, up, unreadable };

const char* HoldsName(HoldsAre holds) {
    switch (holds) {
    case HoldsAre::none: return "no hold";
    case HoldsAre::up: return "a hold up";
    case HoldsAre::unreadable: return "the holds unreadable";
    }
    return "?";
}

void SceneSessionState(FlowStage stage, HoldsAre holds_are) {
    const std::string label = std::string("session state, ") + StageName(stage) + ", " + HoldsName(holds_are);
    const Sandbox sandbox("session");
    const auto root = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(root);
    const auto location = rs::HoldsLocation::From(root);
    {
        // A new record root has its initial hold. It stays for "a hold up" and is acknowledged otherwise.
        CameraHoldSession holds;
        const auto initial = ReadCameraHolds(holds, location, kAliases, kRegistration);
        Must(initial.holds_readable && initial.holds.size() == 1, "a new record root has its initial hold");
        if (holds_are != HoldsAre::up) {
            const auto& hold = initial.holds.front();
            Must(ReleaseCameraHold(holds, location, kAliases, kRegistration, hold.hold_serial, false, true, hold.recovery) ==
                     ReleaseCameraHoldResult::released, "the initial hold is acknowledged");
        }
    }
    if (holds_are == HoldsAre::unreadable) {
        // The folder of the holds is put aside in the temporary root and a file takes its name (the way preview_capture_hold_tests.cpp makes it
        // unreadable).
        Must(Exists(root.Path() / "holds"), "the folder of the holds is there");
        fs::rename(root.Path() / "holds", root.Path() / "holds-test-aside");
        {
            std::ofstream regular_file(root.Path() / "holds");
            regular_file.put('x');
        }
    }
    FakeLive live;
    HoldingProbe probe;
    probe.stage = stage;
    WpdAgentStage3Boundaries<FakeStage2> boundaries{root, [] { return kRegistration; }};
    boundaries.settings_write_hold = [] { return SettingsWriteHoldsCapture(std::nullopt, true); };
    boundaries.recalibration = probe.Boundary();
    Session session(boundaries, live);
    Must(session.SupportsCalibration(), "the session has the calibration");

    const auto answered = session.State();
    const auto* state = std::get_if<WpdAgentV3StatePayload>(&answered);
    Check(state != nullptr, label + ": State() answers a state (not AgentFailure)");
    if (!state) return;
    Check(CheckWpdAgentV3State(*state, &kAliases) == nullptr, label + ": CheckWpdAgentV3State accepts the state");
    const auto sentence = RecalibrationPressRefusalText("calibrating").value_or(std::string{});
    const auto& allowed = state->capture.allowed;
    Check(!allowed.allowed && allowed.reason == sentence, label + ": the capture is refused with the calibration's sentence");
    std::optional<Code> expected;
    if (stage == FlowStage::composing) expected = Code::CaptureRunning;
    else if (holds_are == HoldsAre::unreadable) expected = Code::HoldRecordUnreadable;
    else if (holds_are == HoldsAre::up) expected = Code::CameraHold;
    else expected = Code::CaptureRunning;
    Check(allowed.code == expected, label + ": the code of the capture is " + std::string(WpdAgentV3PressCodeName(*expected)));
    Check(state->holds_readable == (holds_are != HoldsAre::unreadable), label + ": the state says whether the holds could be read");
    Check(state->holds.empty() == (holds_are != HoldsAre::up || stage == FlowStage::composing),
        label + ": a hold is listed exactly when it is up and the desk does not compose");
    for (const auto& press : state->presses)
        if (press.press != WpdAgentV3Press::StopLive)
            Check(!press.allowed && press.reason == sentence, label + ": " + std::string(WpdAgentV3PressName(press.press)) + " is refused with the calibration's sentence");
}

} // namespace

int RunRecalibrationMarkScenes(const std::filesystem::path& fixtures, int& checks_out, int& failures_out) {
    checks = 0;
    failures = 0;
    rig_fixture = ReadAll(fixtures / "calibrated-draft.json");
    if (rig_fixture.empty()) {
        std::cerr << "FAIL: the rig profile fixture is missing\n";
        checks_out = 1;
        failures_out = 1;
        return 1;
    }
    const auto run = [](const char* name, const std::function<void()>& scene) {
        try {
            scene();
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << '\n';
        }
    };
    run("ScenePairCaptureKeepsTheRecord", ScenePairCaptureKeepsTheRecord);
    run("SceneDecidedComposeMarkOf", SceneDecidedComposeMarkOf);
    run("SceneEarlierConditionSentence", SceneEarlierConditionSentence);
    unsigned run_number = 900;
    for (const auto answer : {ConditionAnswer::as_is, ConditionAnswer::empty, ConditionAnswer::throws, ConditionAnswer::earlier}) {
        run(AnswerName(answer), [answer, run_number] { SceneDecidedComposite(answer, run_number); });
        run_number += 10;
    }
    // The window and the agent side by side, over the same files (run numbers 1000 and up).
    run_number = 1000;
    for (const auto& scene : SideBySideScenes()) {
        run(scene.name.c_str(), [&scene, run_number] { RunSideBySide(scene, run_number); });
        run_number += 10;
    }
    run("ScenePreviousRevisionInForce", [run_number] { ScenePreviousRevisionInForce(run_number); });
    run("ScenePairMarkWindowAndAgent", [] { ScenePairMarkWindowAndAgent(0); });
    run("SceneDeskKeepsTheConditionOfItsMark", [] { SceneDeskKeepsTheConditionOfItsMark(1400); });
    for (const auto stage : {FlowStage::computing, FlowStage::result, FlowStage::committing, FlowStage::composing})
        for (const auto holds : {HoldsAre::none, HoldsAre::up, HoldsAre::unreadable})
            run(StageName(stage), [stage, holds] { SceneSessionState(stage, holds); });
    std::cout << "recalibration mark scenes: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    checks_out = checks;
    failures_out = failures;
    return failures == 0 ? 0 : 1;
}
