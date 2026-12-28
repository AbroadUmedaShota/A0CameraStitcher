// The one-button recalibration of the camera agent, without a camera: what the agent's job, confirmation and composite do on files in a
// temporary folder, and what the agent's words and tables say against the flow, the mark, the text and the samples of the optional part
// `calibration` of v3 (the Recalibration press and the answer to `calibration`).
// Nothing outside the temporary folder is read or written; the known folder of the application data is the store's test answer.
//
//  - Tables: every table that the pipe's codec holds a second time (the stages, the actions, the refusals of the flow with the seven codes
//    of the Recalibration press and the order in which the flow looks for them, the verdicts, the kinds of an unchecked calibration, the five
//    marks, the kinds of a row, what each purpose of a capture is given, the limits, the sentences of a refusal) against the header that
//    makes it (the flow, the mark, the text, the capture), and against the samples.
//  - The agent's words against the samples: the entry rows, the rows, the choices and the calibration in force that the desk makes in
//    each stage that it can reach without a job, against the sample of that stage.
//  - The job through the development window's sink and through the agent's sink, with the same request: the verdict, the findings, the
//    screen lines, the candidate, the log, the five records and the sample composite are the same bytes (real computation on rendered
//    pictures for one scene, stand-in computations for the others).
//  - The confirmation through the window's sink and the agent's sink, from the same settings folder: the same tree after it (the
//    revision, the copy of the profile, the mark) and the same record of the confirmation.
//  - The mark that the shared reader answers for the scenes of the design (a chain with and without a record, an earlier record of the
//    window, a record that cannot be read), and the fields that the new revision carries over from the one it was made from.
//  - The desk through its whole way, on the agent's sinks, with stand-in pictures: nothing is written before a person decides; only the
//    decision to use writes, once; the composite after the decision is the composite that the development window's assembly makes of the
//    same originals, with the geometry of the shot, the condition in force when the composing starts (whichever way the person decided) and
//    the position that C was drawn with at the shot (given while that condition is the one the shot was taken under; a calibration that was used
//    replaces the condition, and both screens then give the new revision's own position, a position set by hand dropped with the old one); a
//    pair made with another revision than the flow went by says which; a flow that ends without a decision to use leaves the settings as they
//    were. The window's assembly is a copy in this file (RecalibrationDecidedPosition, WindowDecidedComposite); settings_root_source_tests.cmake
//    holds that copy against the window's own text.
//    A drawing shot that only a deadline stopped is composed by both screens through the same assembly, and compared the same way.
//  - The mark that the desk's composites carry: after "quit" and for a drawing shot that only a deadline stopped, under each of the marks
//    unchecked, lineNotMet, unknown and checked in force (a stand-in reader of the mark), and after a decision to use that could not write:
//    the row calibrationMark, the record in the drawing's run and the log line exactly on the side of "unchecked".
//  - What the two screens judge alike: how a shot ended (the shared RecalibrationCaptureEndOf against the agent's EndCalibrationShot, every
//    combination), and the row, the record and the log line of a composite made while the calibration in force is unchecked, as the wrapper
//    WithComposedOnUncheckedMark gives them to a job that is handed a run (a stand-in job; whether the real pair capture hands its run to the
//    completion is held by agent_stage4_live_agreement_tests.cpp), against what the window's pair capture says.
// Arguments: 1 the repository root, 2 the shared rig profile v2 fixture folder, 3 (optional) a folder to write the summary of the scenes
// to, for the comparison of two builds.
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_registration.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/recalibration_job.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/phase0/experimental/wpd_agent_product_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_desk.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_over.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_calibration.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_session.hpp"
#include "a0/phase0/experimental/wpd_camera_agent_v3_text.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/sha256_hex.hpp"
#include "agent_recalibration_compose.hpp"
#include "record_root_test_seam.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace rs = a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace m2e = a0::m2::experimental;
namespace rc = a0::m2::experimental::recalibration;
namespace cr = a0::m2::experimental::content_registration;
namespace render = a0::m2::render;
namespace ps = a0::phase0::experimental::pair_synthetic;
namespace json = a0::common::protocol_json;
using namespace a0::phase0::experimental;
namespace names = a0::phase0::experimental::wpd_agent_recalibration_pipe_detail;
namespace over = a0::phase0::experimental::wpd_agent_recalibration_over_detail;

int checks = 0;
int failures = 0;

void Check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

struct JsonFailure {
    [[noreturn]] static void Fail(std::string_view code, std::string_view) { throw std::invalid_argument("test json " + std::string(code)); }
};
json::JsonValue Tree(const std::string& text) { return json::BasicJsonParser<JsonFailure>(text).Parse(); }
const json::JsonValue& At(const json::JsonValue& value, const char* key) { return value.object.at(key); }

std::string ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}
void PlaceFile(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}
bool Exists(const fs::path& path) {
    std::error_code ignored;
    return fs::exists(fs::symlink_status(path, ignored));
}
std::string HashOf(const std::string& text) { return ps::Hash()(std::vector<unsigned char>(text.begin(), text.end())); }

// Every path under a folder with the bytes of every file: two snapshots are equal when nothing was added, removed or changed.
std::map<std::string, std::string> Snapshot(const fs::path& folder) {
    std::map<std::string, std::string> result;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::string relative = it->path().lexically_relative(folder).generic_string();
        std::error_code type_error;
        result[relative] = it->is_directory(type_error) ? std::string("dir") : "file:" + ReadAll(it->path());
    }
    return result;
}
// The files only (no folder names), under a folder, with their bytes.
std::map<std::string, std::string> Files(const fs::path& folder) {
    std::map<std::string, std::string> result;
    for (const auto& [name, bytes] : Snapshot(folder))
        if (bytes != "dir") result[name] = bytes;
    return result;
}
bool HasKeyWithSameBytes(const std::map<std::string, std::string>& after, const std::map<std::string, std::string>& before) {
    for (const auto& [name, bytes] : before) {
        const auto found = after.find(name);
        if (found == after.end() || found->second != bytes) return false;
    }
    return true;
}
bool Throws(const std::function<void()>& action) {
    try {
        action();
    } catch (...) {
        return true;
    }
    return false;
}

fs::path repository_root;
fs::path summary_folder;
std::string rig_fixture;

// A temporary folder that stands for the application data folder: the store's known folder is <root>\A0CameraStitcher.
class Sandbox final {
public:
    Sandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        root_ = parent_ / ("a0-agent-recal-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
            std::to_string(++sequence));
        fs::create_directory(root_);
        base_ = root_ / "A0CameraStitcher";
        fs::create_directories(base_ / "phase0");
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(3);
    }
    ~Sandbox() {
        std::error_code ignored;
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() == parent_ && normalized.filename().native().starts_with(L"a0-agent-recal-")) fs::remove_all(normalized, ignored);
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

// ---------------------------------------------------------------------------------------------------------------------------------
// The rig, the settings and the pictures (the scenes of the job's own tests: a rig whose camera B can be moved 30 mm along the sheet)
// ---------------------------------------------------------------------------------------------------------------------------------
std::string RigText() {
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(rig_fixture, 0, {10, 0, 100, 0, 10, 100}), 1, {10, 0, -5660, 0, 10, 100});
}
render::OutputRaster Raster() { return ps::Raster(560000, 100000, 740000, 260000, 254); }

// A settings folder with the profile and the revision r000001. `lower_limit`: the revision carries the lower limit of the correction from the photos.
fs::path MakeSettingsIn(const fs::path& folder, bool lower_limit) {
    auto condition = ps::SampleCondition(folder, RigText(), m2e::MountOrientation::normal, Raster());
    condition.registration.envelope = {5, 1, 0.5, 2};
    condition.registration.surface_envelope = m2e::SurfaceEnvelope{10, 2};
    condition.registration.limits.convergence_px = 0.05;
    condition.registration.limits.minimum_unique_blocks = 2;
    if (lower_limit) condition.registration.photo_correction = m2e::FixedCompositeConditionV3::Registration::PhotoCorrection{0.5};
    m2e::ValidateFixedCompositeConditionV3(condition);
    const auto revisions = folder / std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2e::WriteFixedCompositeConditionV3(revisions, condition);
    return folder;
}
std::optional<m2e::LoadedFixedCompositeConditionV3> Active(const fs::path& settings) {
    return m2e::LoadActiveFixedCompositeRevisionV3(settings / std::string(m2e::kFixedCompositeRevisionFolderName), ps::Hash());
}
void CopyFolder(const fs::path& from, const fs::path& to) { fs::copy(from, to, fs::copy_options::recursive); }

render::Matrix3 MatrixOf(const render::CameraProjection& c) { return c.document_to_image; }
render::Point Project(const render::Matrix3& h, render::Point x) {
    render::Point p{};
    if (!render::TryTransform(h, x, p)) throw std::runtime_error("projection failed");
    return p;
}
// The pose of B for a camera moved by `shift_mm` along the sheet's x, found on the model.
cr::PoseParameters PoseForShift(const render::CameraProjection& camera_b, double shift_mm) {
    const cr::PoseModel model(camera_b);
    const render::Point x0{934, 236};
    const auto target = Project(MatrixOf(camera_b), {x0.x - shift_mm, x0.y});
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

// The stand-in for the computation: the real pieces after the estimate (the candidate and its creation check) on a proposal that says
// "verified". `unusable`: the creation check could not be made, which the job turns into an unchecked calibration; `displacement`,
// `no_overlap` and `tilt` are refusals.
enum class Fake { ready, unchecked_profile, displacement, no_overlap, tilt };
constexpr const char* kRecord = "{\"schema\":\"test-record\"}";
rc::Proposal FakeProposal(Fake mode, const rc::Inputs& in) {
    if (in.progress)
        for (const auto stage : {rc::Stage::wide_search, rc::Stage::fine_fit}) in.progress(stage);
    rc::Proposal p;
    if (mode == Fake::no_overlap) {
        p.refusals = {rc::Refusal::no_overlap};
        p.refusal_reason[rc::Refusal::no_overlap] = "insufficient-tiles";
        p.wide_performed = true;
        p.wide.determined = false;
        p.wide.reason = "insufficient-tiles";
        p.detail = "wide search: insufficient-tiles";
        return p;
    }
    const auto parent = a0::m2::RigProfileV2::Parse(in.profile_bytes).ValidateCalibrationForEvaluation(in.active.raster, render::Resampling::bilinear);
    const auto pose = PoseForShift(parent.camera_b, 30.0);
    const rc::ProfileFit fit{0.1, 0.3, 50};
    p = rc::ProposeFromPose(in, pose, fit, kRecord);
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
    switch (mode) {
    case Fake::ready:
        p.ready = p.candidate.has_value() && p.refusals.empty();
        break;
    case Fake::unchecked_profile:
        p.candidate.reset();
        p.ready = false;
        p.refusals = {rc::Refusal::reestimate_not_verified};
        p.verification.state = cr::RegistrationState::undetermined;
        p.verification.passed = false;
        p.verification.reasons = {"too-few-points"};
        p.verification.evidence.rival_anchor_support = 0;
        p.verification.evidence.outer_iterations = 1;
        break;
    case Fake::displacement:
        p.candidate.reset();
        p.ready = false;
        p.refusals = {rc::Refusal::reestimate_displacement};
        p.verification.passed = false;
        p.verification.seam_displacement_px = 3.0;
        break;
    case Fake::tilt:
        p.candidate.reset();
        p.ready = false;
        p.refusals = {rc::Refusal::estimate_not_verified, rc::Refusal::tilt_exceeded};
        p.estimate.state = cr::RegistrationState::out_of_envelope;
        p.estimate.reasons = {"residual-shape"};
        break;
    case Fake::no_overlap:
        break;
    }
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
RecalibrationComputation FakeComputation(Fake mode) {
    RecalibrationComputation c;
    c.propose = [mode](const rc::Inputs& in) { return FakeProposal(mode, in); };
    c.measure_grid = [](const render::BgrImage&, std::string_view alias, const render::CameraProjection&) {
        return FakeReading(alias == "CAM-A" ? 0 : 1);
    };
    c.propose_from_mat = [mode](const rc::Inputs& in, const std::array<rc::MatGridReading, 2>&, const std::array<std::string, 2>&, std::int64_t) {
        return FakeProposal(mode, in);
    };
    return c;
}

// The pictures of the real computation: a paper with a texture that both cameras see (camera A moved 20 mm and camera B 50 mm).
struct Texture {
    static constexpr double kLeft = -30, kTop = -30;
    struct Octave {
        double spacing, amplitude;
        int columns, rows;
        std::vector<float> nodes;
    };
    std::vector<Octave> octaves;
    explicit Texture(std::uint64_t seed) {
        const double widths[]{10.0, 4.0, 1.6};
        const double amplitudes[]{70.0, 55.0, 45.0};
        std::uint64_t state = seed;
        const auto next = [&] {
            state += 0x9e3779b97f4a7c15ull;
            std::uint64_t z = state;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            z ^= z >> 31;
            return z;
        };
        for (int k = 0; k < 3; ++k) {
            Octave o{widths[k], amplitudes[k], static_cast<int>(1400 / widths[k]) + 3, static_cast<int>(560 / widths[k]) + 3, {}};
            o.nodes.resize(static_cast<std::size_t>(o.columns) * static_cast<std::size_t>(o.rows));
            for (auto& v : o.nodes) v = static_cast<float>(static_cast<double>(next() >> 11) / 9007199254740992.0 * 2.0 - 1.0);
            octaves.push_back(std::move(o));
        }
    }
    [[nodiscard]] double operator()(double x, double y) const {
        double value = 128;
        for (const auto& o : octaves) {
            const double gx = (x - kLeft) / o.spacing, gy = (y - kTop) / o.spacing;
            const int ix = std::clamp(static_cast<int>(std::floor(gx)), 0, o.columns - 2), iy = std::clamp(static_cast<int>(std::floor(gy)), 0, o.rows - 2);
            const double tx = std::clamp(gx - ix, 0.0, 1.0), ty = std::clamp(gy - iy, 0.0, 1.0);
            const double sx = tx * tx * (3 - 2 * tx), sy = ty * ty * (3 - 2 * ty);
            const auto node = [&](int cx, int cy) {
                return static_cast<double>(o.nodes[static_cast<std::size_t>(cy) * static_cast<std::size_t>(o.columns) + static_cast<std::size_t>(cx)]);
            };
            const double top = node(ix, iy) * (1 - sx) + node(ix + 1, iy) * sx, bottom = node(ix, iy + 1) * (1 - sx) + node(ix + 1, iy + 1) * sx;
            value += o.amplitude * (top * (1 - sy) + bottom * sy);
        }
        return value;
    }
};
render::BgrImage RenderFrame(const render::Matrix3& h, const Texture& paper) {
    render::BgrImage image{ps::kWidth, ps::kHeight, std::vector<std::uint8_t>(static_cast<std::size_t>(ps::kWidth) * ps::kHeight * 3)};
    const auto inverse = render::Invert(h);
    std::vector<std::thread> threads;
    for (unsigned w = 0; w < 2; ++w)
        threads.emplace_back([&, w] {
            for (unsigned v = w; v < ps::kHeight; v += 2)
                for (unsigned u = 0; u < ps::kWidth; ++u) {
                    render::Point sheet{};
                    const auto value = render::TryTransform(inverse, {static_cast<double>(u), static_cast<double>(v)}, sheet) ? paper(sheet.x, sheet.y) : 128.0;
                    auto* at = &image.bgr[(static_cast<std::size_t>(v) * ps::kWidth + u) * 3];
                    at[0] = at[1] = at[2] = static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
                }
        });
    for (auto& t : threads) t.join();
    return image;
}
render::Matrix3 Multiply(const render::Matrix3& a, const render::Matrix3& b) {
    render::Matrix3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k) r[static_cast<std::size_t>(3 * i + j)] += a[static_cast<std::size_t>(3 * i + k)] * b[static_cast<std::size_t>(3 * k + j)];
    return r;
}
ps::Frames RenderedPair(const fs::path& folder) {
    const Texture paper(7919317);
    const render::Matrix3 a0{10, 0, 100, 0, 10, 100, 0, 0, 1}, b0{10, 0, -5660, 0, 10, 100, 0, 0, 1};
    const auto moved = [](double mm) { return render::Matrix3{1, 0, -mm, 0, 1, 0, 0, 0, 1}; };
    return ps::WriteFrames(folder, RenderFrame(Multiply(a0, moved(20)), paper), RenderFrame(Multiply(b0, moved(50)), paper));
}

constexpr const char* kMeasuredAt = "2000-01-01T00:00:00Z";
const auto kNow = std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2000} / 1 / 1} + std::chrono::hours(12)};

RecalibrationJobRequest JobRequest(const fs::path& settings, const ps::Frames& frames, const std::string& pair_id, const fs::path& staging,
    RecalibrationComputation computation) {
    RecalibrationJobRequest request;
    request.original_a = frames.a;
    request.original_b = frames.b;
    request.pair_id = pair_id;
    request.measured_at_utc = kMeasuredAt;
    request.settings_folder = settings;
    request.staging_folder = staging;
    request.hash = ps::Hash();
    request.live_view_stopped = true;
    request.thread_count = 2;
    request.now = kNow;
    request.computation = std::move(computation);
    return request;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 1. Tables
// ---------------------------------------------------------------------------------------------------------------------------------
json::JsonValue Fixture(const std::string& name) {
    const fs::path path = repository_root / "tests" / "fixtures" / "wpd-camera-agent-v3" / name;
    const auto text = ReadAll(path);
    Check(!text.empty(), "the sample is there: " + name);
    return text.empty() ? json::JsonValue{} : Tree(text);
}
std::vector<std::string> StringsOf(const json::JsonValue& array) {
    std::vector<std::string> result;
    for (const auto& item : array.array) result.push_back(item.string);
    return result;
}

// ---- The order in which the flow looks for a refusal, and the code of the Recalibration press that says each one ----
// v3 gives the Recalibration press no code of its own: every refusal of the flow is said with one of the seven codes of CapturePair
// (PressCodeOf), and the reason with the refusal row of the answer to `calibration` (RefusalSentenceOf). So the order is held on the words of
// the flow (RecalibrationRefusal), in the order of the closed v4 index, and each word is held to a code of the press and to a sentence.
struct FlowCase {
    RecalibrationFlowState state;
    RecalibrationHostFacts facts;
    RecalibrationFlowEvent event;
};
using Obstacle = std::function<void(FlowCase&)>;
using Obstacles = std::vector<std::pair<RecalibrationRefusal, Obstacle>>;

RecalibrationHostFacts GoodHostFacts() {
    RecalibrationHostFacts facts;
    facts.live_running = true;
    facts.composite_ready = true;
    facts.condition_available = true;
    facts.condition_sha256 = "c";
    facts.registration_sha256 = "r";
    return facts;
}

// For one action of the Recalibration press: the base case (nothing is in the way), and what puts each refusal in the way alone, in the
// order in which the flow looks. `shot` is the shot the refusal's sentence is said for.
void CheckRefusalOrder(const std::string& label, const FlowCase& base, RecalibrationShot shot, const Obstacles& obstacles) {
    Check(RecalibrationFlowApply(base.state, base.event, base.facts).accepted, label + ": nothing in the way is accepted");
    for (const auto& [refusal, obstacle] : obstacles) {
        const std::string word(RecalibrationRefusalCode(refusal));
        FlowCase one = base;
        obstacle(one);
        const auto step = RecalibrationFlowApply(one.state, one.event, one.facts);
        Check(!step.accepted && step.refusal == refusal, label + ": alone, the obstacle gives its own refusal: " + word);
        const auto code = names::PressCodeOf(refusal);
        Check(code.has_value() && IsWpdAgentV3PressCodeOf(WpdAgentV3Press::Recalibration, *code),
            label + ": the refusal is said with a code of the Recalibration press: " + word);
        Check(!names::RefusalSentenceOf(refusal, shot).empty(), label + ": the refusal has the sentence of its row: " + word);
    }
    // Two at once: the one that the flow looks for first.
    for (std::size_t first = 0; first < obstacles.size(); ++first) {
        for (std::size_t second = first + 1; second < obstacles.size(); ++second) {
            FlowCase both = base;
            obstacles[second].second(both);
            obstacles[first].second(both);
            const auto step = RecalibrationFlowApply(both.state, both.event, both.facts);
            Check(!step.accepted && step.refusal == obstacles[first].first, label + ": with both " +
                std::string(RecalibrationRefusalCode(obstacles[first].first)) + " and " + std::string(RecalibrationRefusalCode(obstacles[second].first)) +
                " the first is said");
        }
    }
}

// The presses of the fixed table and the two optional presses that hold the cameras, by the kind that the session gives the flow
// (CalibrationKindOf of the v3 session, which is private: the list is written here as the session's switch reads, and is kept in step by hand).
struct KindPresses {
    WpdAgentRecalibrationPressKind kind;
    std::vector<WpdAgentV3Press> presses;
};
std::vector<KindPresses> PressesByKind() {
    using P = WpdAgentV3Press;
    return {
        {WpdAgentRecalibrationPressKind::stop_live, {P::StopLive}},
        {WpdAgentRecalibrationPressKind::holds_cameras, {P::CameraSettings, P::PrepareRecordingDestination}},
        {WpdAgentRecalibrationPressKind::other, {P::StartLive, P::StepPosition, P::CapturePair, P::ReturnToAutomatic, P::ReleaseCameraHold,
            P::ApproveCaptureSettings, P::AutoFocus, P::FocusNear, P::FocusFar, P::AutoAdjust}},
    };
}

void TestRefusalOrder() {
    using R = RecalibrationRefusal;
    const auto at = [](RecalibrationPhase phase) {
        RecalibrationFlowState state;
        state.phase = phase;
        state.flow_serial = 7;
        state.outcome_id = 9;
        return state;
    };
    {   // open
        FlowCase base{at(RecalibrationPhase::idle), GoodHostFacts(), RecalibrationFlowEvent::Open()};
        CheckRefusalOrder("open", base, RecalibrationShot::mat, {
            {R::capture_running, [](FlowCase& c) { c.facts.capture_running = true; }},
            {R::busy, [](FlowCase& c) { c.state.phase = RecalibrationPhase::guide; }},
            {R::live_not_running, [](FlowCase& c) { c.facts.live_running = false; }},
            {R::composite_not_ready, [](FlowCase& c) { c.facts.composite_ready = false; }},
            {R::lifetime_short, [](FlowCase& c) { c.facts.lifetime_short = true; }}});
    }
    {   // shootDrawing, which has every refusal of a shot (shootMat has the same but the last two)
        auto state = at(RecalibrationPhase::awaiting_drawing);
        state.mat_held = true;
        state.mat_condition_sha256 = "c";
        state.mat_registration_sha256 = "r";
        FlowCase base{state, GoodHostFacts(), RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, 7)};
        CheckRefusalOrder("shootDrawing", base, RecalibrationShot::drawing, {
            {R::capture_running, [](FlowCase& c) { c.facts.capture_running = true; }},
            {R::flow_changed, [](FlowCase& c) { c.event.seen_flow_serial = 8; }},
            {R::shot_not_offered, [](FlowCase& c) { c.state.phase = RecalibrationPhase::guide; }},
            {R::hold_record_unreadable, [](FlowCase& c) { c.facts.hold_record_unreadable = true; }},
            {R::camera_hold, [](FlowCase& c) { c.facts.camera_hold = true; }},
            {R::live_not_running, [](FlowCase& c) { c.facts.live_running = false; }},
            {R::no_condition, [](FlowCase& c) { c.facts.condition_available = false; }},
            {R::composite_not_ready, [](FlowCase& c) { c.facts.composite_ready = false; }},
            {R::settings_write_hold, [](FlowCase& c) { c.facts.settings_write_hold = true; }},
            {R::lifetime_short, [](FlowCase& c) { c.facts.lifetime_short = true; }},
            {R::condition_changed, [](FlowCase& c) { c.facts.condition_sha256 = "x"; }},
            {R::registration_changed, [](FlowCase& c) { c.facts.registration_sha256 = "y"; }}});
    }
    {   // abort
        FlowCase base{at(RecalibrationPhase::computing), GoodHostFacts(), RecalibrationFlowEvent::Abort(7)};
        CheckRefusalOrder("abort", base, RecalibrationShot::mat, {
            {R::capture_running, [](FlowCase& c) { c.facts.capture_running = true; }},
            {R::flow_changed, [](FlowCase& c) { c.event.seen_flow_serial = 8; }},
            {R::not_computing, [](FlowCase& c) { c.state.phase = RecalibrationPhase::result; }}});
    }
    {   // use (and the other decisions)
        auto state = at(RecalibrationPhase::result);
        state.has_outcome = true;
        state.verdict = RecalibrationVerdict::usable;
        FlowCase base{state, GoodHostFacts(), RecalibrationFlowEvent::Decide(RecalibrationDecision::use, 7, 9)};
        CheckRefusalOrder("use", base, RecalibrationShot::mat, {
            {R::capture_running, [](FlowCase& c) { c.facts.capture_running = true; }},
            {R::flow_changed, [](FlowCase& c) { c.event.seen_flow_serial = 8; }},
            {R::outcome_changed, [](FlowCase& c) { c.event.seen_outcome_id = 10; }},
            {R::decision_not_offered, [](FlowCase& c) { c.event.decision = RecalibrationDecision::use_unchecked; }}});
    }
    {   // leave
        FlowCase base{at(RecalibrationPhase::guide), GoodHostFacts(), RecalibrationFlowEvent::Leave(7)};
        CheckRefusalOrder("leave", base, RecalibrationShot::mat, {
            {R::capture_running, [](FlowCase& c) { c.facts.capture_running = true; }},
            {R::flow_changed, [](FlowCase& c) { c.event.seen_flow_serial = 8; }}});
    }
    // The other presses during a calibration, by their kind: what the flow says is a code of every press of that kind, and the sentence of
    // the refusal is one that the Agent may send (the session carries it in capture.allowed and in the rows).
    for (std::size_t phase_index = 0; phase_index < kRecalibrationPhaseCount; ++phase_index) {
        const auto phase = static_cast<RecalibrationPhase>(phase_index);
        for (const auto& [kind, presses] : PressesByKind()) {
            const auto refusal = RecalibrationJudgeOtherPress(phase, over::OtherPressOf(kind));
            if (refusal == RecalibrationRefusal::none) continue;
            const auto code = names::PressCodeOf(refusal);
            for (const auto press : presses)
                Check(code && IsWpdAgentV3PressCodeOf(press, *code), "a refusal of the flow is in the table of the press: " +
                    std::string(WpdAgentV3PressName(press)) + " in " + std::string(RecalibrationPhaseCode(phase)));
            Check(!names::RefusalSentenceOf(refusal, RecalibrationShot::mat).empty(), "a refusal of another press has its sentence in " +
                std::string(RecalibrationPhaseCode(phase)));
        }
    }
}

// The kinds of the rows that the samples of the answer to `calibration` carry (entryRows, rows, inForce.rows, suggest.rows).
std::set<std::string> SampleRowKinds() {
    std::set<std::string> kinds;
    const auto add = [&kinds](const json::JsonValue& rows) {
        for (const auto& row : rows.array) kinds.insert(At(row, "kind").string);
    };
    std::error_code error;
    const auto folder = repository_root / "tests" / "fixtures" / "wpd-camera-agent-v3";
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (!name.starts_with("calibration-state-") || !name.ends_with(".response.json")) continue;
        const auto payload = At(Tree(ReadAll(it->path())), "payload");
        add(At(payload, "entryRows"));
        add(At(payload, "rows"));
        add(At(At(payload, "inForce"), "rows"));
        if (At(payload, "suggest").kind != json::JsonKind::null_value) add(At(At(payload, "suggest"), "rows"));
    }
    return kinds;
}

void TestTables() {
    const auto index = Fixture("index.json");
    if (index.object.empty()) return;
    const auto& section = At(index, "calibration");

    // The part's names: its operation, the name of its answer and its press.
    Check(At(section, "operation").string == WpdAgentV3OperationName(WpdAgentV3Operation::Calibration), "the operation of the part is the codec's");
    Check(At(section, "resultCode").string == kWpdAgentV3ResultCalibration, "the answer of the part is the codec's");
    Check(At(section, "press").string == WpdAgentV3PressName(WpdAgentV3Press::Recalibration) &&
        WpdAgentV3PressFromName(At(section, "press").string) == WpdAgentV3Press::Recalibration, "the press of the part is the codec's, both ways");

    // The stages: the flow's nine, in the order and the spelling of the pipe and of the samples.
    const auto sample_phases = StringsOf(At(section, "phases"));
    Check(kRecalibrationPhaseCount == kWpdAgentV3CalibrationPhaseNames.size() && sample_phases.size() == kRecalibrationPhaseCount, "nine stages in the flow, the codec and the samples");
    for (std::size_t i = 0; i < kRecalibrationPhaseCount; ++i) {
        const auto phase = static_cast<RecalibrationPhase>(i);
        const auto pipe = names::PipePhaseOf(phase);
        Check(static_cast<std::size_t>(pipe) == i, "the stage keeps its place: " + std::string(RecalibrationPhaseCode(phase)));
        Check(RecalibrationPhaseCode(phase) == WpdAgentV3CalibrationPhaseName(pipe), "the flow's name of a stage is the pipe's: " + std::string(RecalibrationPhaseCode(phase)));
        Check(i < sample_phases.size() && sample_phases[i] == RecalibrationPhaseCode(phase), "the sample's name of a stage is the flow's: " + std::string(RecalibrationPhaseCode(phase)));
    }

    // The actions: the flow's ten without the one-pair shot, the pipe's nine.
    const auto sample_actions = StringsOf(At(section, "actions"));
    Check(sample_actions.size() == kWpdAgentV3RecalibrationActionNames.size(), "nine actions in the codec and the samples");
    std::size_t action_seen = 0;
    for (std::size_t i = 0; i < 10; ++i) {
        const auto action = static_cast<RecalibrationAction>(i);
        const auto pipe = names::PipeActionOf(action);
        if (action == RecalibrationAction::shoot_single) {
            Check(!pipe.has_value(), "the one-pair shot is not an action of the pipe");
            continue;
        }
        Check(pipe.has_value() && WpdAgentV3RecalibrationActionName(*pipe) == RecalibrationActionCode(action), "the flow's name of an action is the pipe's: " + std::string(RecalibrationActionCode(action)));
        Check(pipe && static_cast<std::size_t>(*pipe) == action_seen, "the action keeps its place among the pipe's: " + std::string(RecalibrationActionCode(action)));
        Check(action_seen < sample_actions.size() && sample_actions[action_seen] == RecalibrationActionCode(action), "the sample's action is the flow's: " + std::string(RecalibrationActionCode(action)));
        Check(RecalibrationActionLabel(action).has_value(), "an action has its label: " + std::string(RecalibrationActionCode(action)));
        ++action_seen;
    }

    // The decisions and the shots. v3 has no table of either: a decision is the action of the same word, and a shot is the action of its
    // own (shootMat, shootDrawing). The action of the press is turned into the flow's event with the serials it was sent with.
    for (const auto decision : {RecalibrationDecision::use, RecalibrationDecision::use_unchecked, RecalibrationDecision::retake, RecalibrationDecision::quit}) {
        const std::string word(RecalibrationDecisionCode(decision));
        const auto action = WpdAgentV3RecalibrationActionFromName(word);
        Check(action.has_value() && WpdAgentV3RecalibrationActionNamesFlow(*action) && WpdAgentV3RecalibrationActionNamesOutcome(*action),
            "a decision is the action of the same word, sent with the flow serial and the outcome id: " + word);
        if (!action) continue;
        WpdAgentV3Request request;
        request.recalibration_action = *action;
        request.seen_flow_serial = 7;
        request.seen_outcome_id = 9;
        const auto event = over::FlowEventOf(request);
        Check(event.kind == RecalibrationEventKind::press_decide && event.decision == decision && event.seen_flow_serial == 7 && event.seen_outcome_id == 9,
            "the action of a decision is that decision of the flow, under the serials it was sent with: " + word);
    }
    for (const auto& [action, shot] : {std::pair{WpdAgentV3RecalibrationAction::ShootMat, RecalibrationShot::mat},
             std::pair{WpdAgentV3RecalibrationAction::ShootDrawing, RecalibrationShot::drawing}}) {
        WpdAgentV3Request request;
        request.recalibration_action = action;
        request.seen_flow_serial = 7;
        const auto event = over::FlowEventOf(request);
        Check(event.kind == RecalibrationEventKind::press_shoot && event.shot == shot && event.seen_flow_serial == 7 && over::ShotOf(request) == shot,
            "the action of a shot is that shot of the flow, and its refusal is said for that shot: " + std::string(RecalibrationShotCode(shot)));
        Check(WpdAgentV3RecalibrationActionNamesFlow(action) && !WpdAgentV3RecalibrationActionNamesOutcome(action), "a shot is sent with the flow serial only");
    }

    // The refusals of the flow (17) and the codes of the Recalibration press: the seven codes of CapturePair, in the order of the samples.
    const auto sample_codes = StringsOf(At(section, "pressNotAllowedCodes"));
    const auto press_codes = WpdAgentV3PressCodesOf(WpdAgentV3Press::Recalibration);
    const auto pair_codes = WpdAgentV3PressCodesOf(WpdAgentV3Press::CapturePair);
    Check(press_codes.size() == sample_codes.size() && std::ranges::equal(press_codes, pair_codes), "the Recalibration press has the seven codes of CapturePair, and the samples name as many");
    for (std::size_t i = 0; i < press_codes.size() && i < sample_codes.size(); ++i)
        Check(WpdAgentV3PressCodeName(press_codes[i]) == sample_codes[i], "the sample's code of the press is the codec's, in its place: " + sample_codes[i]);
    for (std::size_t i = 1; i < 18; ++i) {
        const auto refusal = static_cast<RecalibrationRefusal>(i);
        const std::string word(RecalibrationRefusalCode(refusal));
        const auto code = names::PressCodeOf(refusal);
        Check(code.has_value() && IsWpdAgentV3PressCodeOf(WpdAgentV3Press::Recalibration, *code), "every refusal of the flow is said with a code of the press: " + word);
        const auto own = RecalibrationPressRefusalText(word);
        if (own) {
            // One of the eleven that the flow adds: a word that is not a code of v3 (the 17 codes are not added to), said by its own sentence.
            Check(!WpdAgentV3PressCodeFromName(word).has_value(), "a word of the flow's eleven is not a code of the pipe: " + word);
            Check(names::RefusalSentenceOf(refusal, RecalibrationShot::mat) == *own, "a word of the flow's eleven is said by its own sentence: " + word);
        } else {
            // The other six are the earlier refusals of the same word, said by the capture's sentence of that code.
            Check(code && WpdAgentV3PressCodeName(*code) == word, "a refusal without a sentence of its own is the code of the same word: " + word);
            const auto found = std::ranges::find(capture_stage_text::kPressRefusals, std::string_view(word), &capture_stage_text::Refusal::code);
            Check(found != capture_stage_text::kPressRefusals.end() && names::RefusalSentenceOf(refusal, RecalibrationShot::mat) == found->text,
                "and is said by the capture's sentence of that code: " + word);
        }
    }
    Check(!names::PressCodeOf(RecalibrationRefusal::none).has_value() && names::RefusalSentenceOf(RecalibrationRefusal::none, RecalibrationShot::mat).empty(),
        "no refusal is no code and no sentence");
    for (const auto refusal : {RecalibrationRefusal::camera_hold, RecalibrationRefusal::hold_record_unreadable})
        Check(names::RefusalSentenceOf(refusal, RecalibrationShot::drawing) == RecalibrationSentenceText(RecalibrationDrawingShotHeldSentence()),
            "a hold that refuses the drawing's shot is said by the sentence of the drawing's shot: " + std::string(RecalibrationRefusalCode(refusal)));
    for (const auto& words : kRecalibrationPressRefusals)
        Check(!WpdAgentV3PressCodeFromName(words.code).has_value(), "the flow's eleven add no code to the pipe: " + std::string(words.code));

    TestRefusalOrder();

    // The verdicts and the kinds of an unchecked calibration: the part spells with hyphens, the pipe in camel case.
    const auto camel = [](std::string_view kebab) {
        std::string out;
        bool up = false;
        for (const char ch : kebab) {
            if (ch == '-') {
                up = true;
                continue;
            }
            out += up ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch;
            up = false;
        }
        return out;
    };
    const auto sample_verdicts = StringsOf(At(section, "verdicts"));
    const std::array<RecalibrationVerdict, 3> verdicts{RecalibrationVerdict::usable, RecalibrationVerdict::usable_unverified, RecalibrationVerdict::unusable};
    for (std::size_t i = 0; i < verdicts.size(); ++i) {
        const auto pipe = names::PipeVerdictOf(verdicts[i]);
        Check(static_cast<std::size_t>(pipe) == i && camel(RecalibrationVerdictCode(verdicts[i])) == WpdAgentV3VerdictName(pipe), "the verdict keeps its place and its word: " + std::string(RecalibrationVerdictCode(verdicts[i])));
        Check(i < sample_verdicts.size() && sample_verdicts[i] == WpdAgentV3VerdictName(pipe), "the sample's verdict is the pipe's: " + std::string(WpdAgentV3VerdictName(pipe)));
    }
    const auto sample_kinds = StringsOf(At(section, "unverifiedKinds"));
    const std::array<RecalibrationUnverifiedKind, 3> kinds{RecalibrationUnverifiedKind::none, RecalibrationUnverifiedKind::unchecked, RecalibrationUnverifiedKind::line_not_met};
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        const auto pipe = names::PipeUnverifiedKindOf(kinds[i]);
        Check(static_cast<std::size_t>(pipe) == i && camel(RecalibrationUnverifiedKindCode(kinds[i])) == WpdAgentV3UnverifiedKindName(pipe), "the kind keeps its place and its word: " + std::string(RecalibrationUnverifiedKindCode(kinds[i])));
        Check(i < sample_kinds.size() && sample_kinds[i] == WpdAgentV3UnverifiedKindName(pipe), "the sample's kind is the pipe's");
    }

    // The five states of the mark, their words, and which of them say something (a chip, a row).
    const auto sample_marks = StringsOf(At(section, "marks"));
    const std::array<RecalibrationMarkState, 5> marks{RecalibrationMarkState::checked, RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met,
        RecalibrationMarkState::unknown, RecalibrationMarkState::not_calibrated};
    for (std::size_t i = 0; i < marks.size(); ++i) {
        const auto pipe = names::PipeMarkOf(marks[i]);
        Check(static_cast<std::size_t>(pipe) == i && RecalibrationMarkStateCode(marks[i]) == WpdAgentV3MarkName(pipe), "the mark keeps its place and its word: " + std::string(RecalibrationMarkStateCode(marks[i])));
        Check(i < sample_marks.size() && sample_marks[i] == RecalibrationMarkStateCode(marks[i]), "the sample's mark is the part's");
        const bool says = pipe != WpdAgentV3Mark::Checked && pipe != WpdAgentV3Mark::NotCalibrated;
        Check(RecalibrationMarkChip(marks[i]).has_value() == says, "the chip is there for the three unchecked states only: " + std::string(RecalibrationMarkStateCode(marks[i])));
        Check(RecalibrationMarkRow(marks[i]).has_value() == says, "the row of the mark is there for the three unchecked states only: " + std::string(RecalibrationMarkStateCode(marks[i])));
        Check(RecalibrationMarkIsUnchecked(marks[i]) == says, "the three unchecked states are those that say something: " + std::string(RecalibrationMarkStateCode(marks[i])));
    }

    // The kinds of a row. The v3 index has no table of them (a reader shows an unknown kind as plain text): every kind that a sample of the
    // answer carries is one of the nine that the part writes.
    std::set<std::string> part_kinds;
    for (std::size_t i = 0; i < kRecalibrationRowKindCount; ++i) part_kinds.insert(std::string(RecalibrationRowKindCode(static_cast<RecalibrationRowKind>(i))));
    Check(part_kinds.size() == kRecalibrationRowKindCount, "nine kinds of a row, each with its own word");
    const auto sample_row_kinds = SampleRowKinds();
    Check(!sample_row_kinds.empty(), "the samples of the answer carry rows");
    for (const auto& kind : sample_row_kinds) Check(part_kinds.contains(kind), "a kind of a row in the samples is one the part writes: " + kind);

    // What each purpose of a capture is given (R0 5.2). v3 carries no word of the purpose on the pipe, so only the rules are held.
    Check(ShouldComposeAtCapture(WpdAgentCapturePurpose::pair) && !ShouldComposeAtCapture(WpdAgentCapturePurpose::calibration_mat) &&
        !ShouldComposeAtCapture(WpdAgentCapturePurpose::calibration_drawing) && !ShouldComposeAtCapture(WpdAgentCapturePurpose::calibration_decided), "only a pair capture is composed at the capture");
    Check(ShouldMeasureTilt(WpdAgentCapturePurpose::pair) && !ShouldMeasureTilt(WpdAgentCapturePurpose::calibration_mat) &&
        !ShouldMeasureTilt(WpdAgentCapturePurpose::calibration_drawing) && !ShouldMeasureTilt(WpdAgentCapturePurpose::calibration_decided), "only a pair capture is measured for the level");
    Check(ShouldApplyVerifiedReview(WpdAgentCapturePurpose::pair) && !ShouldApplyVerifiedReview(WpdAgentCapturePurpose::calibration_mat) &&
        !ShouldApplyVerifiedReview(WpdAgentCapturePurpose::calibration_drawing) && !ShouldApplyVerifiedReview(WpdAgentCapturePurpose::calibration_decided),
        "only a pair capture gives its verified report to the live view");

    // The limits that the part and the pipe hold twice.
    const auto& limits = At(section, "limits");
    Check(At(limits, "maxRows").string == std::to_string(kWpdAgentV3MaxCalibrationRows), "the sample's limit of the rows is the codec's");
    Check(At(limits, "maxChoices").string == std::to_string(kWpdAgentV3MaxCalibrationChoices), "the sample's limit of the choices is the codec's");
    Check(At(limits, "maxImages").string == std::to_string(kWpdAgentV3MaxOutcomeImages), "the sample's limit of an outcome's pictures is the codec's");
    Check(At(limits, "maxSequence").string == std::to_string(kWpdAgentV3MaxSequence), "the sample's largest revision is the codec's");
    Check(At(limits, "maxCounter").string == std::to_string(kWpdAgentV3MaxCounter), "the sample's largest counter is the codec's");
    Check(At(limits, "maxTextBytes").string == std::to_string(kWpdAgentMaxTextBytes), "the sample's longest sentence is the codec's");
    const auto sample_parts = StringsOf(At(section, "imageParts"));
    Check(sample_parts.size() == kWpdAgentV3MaxOutcomeImages && sample_parts[0] == WpdAgentV3ImagePartName(WpdAgentV3ImagePart::Sample) &&
        sample_parts[1] == WpdAgentV3ImagePartName(WpdAgentV3ImagePart::SeamCrops), "two parts of an outcome's pictures");
    Check(kWpdAgentV3MaxCounter == kRecalibrationSerialMax, "the largest flow serial is the largest counter of the pipe");
    Check(kWpdAgentV3MaxSequence == 999999 && rs::RevisionNumber::Check(kWpdAgentV3MaxSequence).has_value() && !rs::RevisionNumber::Check(kWpdAgentV3MaxSequence + 1).has_value() &&
        !rs::RevisionNumber::Check(0).has_value(), "the largest revision of the pipe is the largest that the settings entrance writes");
    Check(kRecalibrationSeamCropsName == "seam-crops.png", "the picture of the seam crops has the name that the pipe's document gives");
    std::size_t most_choices = 0;
    for (std::size_t phase = 0; phase < kRecalibrationPhaseCount; ++phase)
        for (const auto verdict : verdicts)
            for (const bool aborted : {false, true}) {
                RecalibrationFlowState state;
                state.phase = static_cast<RecalibrationPhase>(phase);
                state.has_outcome = true;
                state.verdict = verdict;
                state.abort_requested = aborted;
                const auto facts = GoodHostFacts();
                std::size_t pipe_choices = 0;
                for (const auto& choice : RecalibrationChoicesOf(state, facts))
                    if (names::PipeActionOf(choice.action)) ++pipe_choices;
                most_choices = std::max(most_choices, pipe_choices);
            }
    Check(most_choices <= kWpdAgentV3MaxCalibrationChoices && most_choices >= 3, "no stage of the flow offers more choices than the pipe allows (" + std::to_string(most_choices) + ")");

    // The sentences of a refusal in hello: the capture's 17, one for each code, in the order of the codes, byte for byte. The flow's eleven
    // are not in hello: they are said by the refusal row of the answer to `calibration`.
    const auto hello = Fixture("hello.response.json");
    if (hello.object.empty()) return;
    const auto& sample_refusals = At(At(hello, "payload"), "pressRefusals").array;
    Check(sample_refusals.size() == kWpdAgentV3PressCodeNames.size() && capture_stage_text::kPressRefusals.size() == kWpdAgentV3PressCodeNames.size(),
        "one sentence of a refusal for each code, in the capture's table and in the sample");
    for (std::size_t i = 0; i < sample_refusals.size() && i < capture_stage_text::kPressRefusals.size(); ++i) {
        const auto& entry = capture_stage_text::kPressRefusals[i];
        const std::string name(entry.code);
        Check(name == kWpdAgentV3PressCodeNames[i] && IsWpdAgentV3DisplayText(entry.text), "a sentence of a refusal is in the order of the codes and is one that may be sent: " + name);
        Check(At(sample_refusals[i], "code").string == name && At(sample_refusals[i], "text").string == entry.text, "the sentence of the refusal is the sample's, byte for byte: " + name);
        Check(!RecalibrationPressRefusalText(name).has_value(), "no code of hello is a word of the flow's eleven: " + name);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 2. The agent's words against the samples (every stage that the desk reaches without a job)
// ---------------------------------------------------------------------------------------------------------------------------------
WpdAgentRecalibrationFacts GoodFacts() {
    WpdAgentRecalibrationFacts facts;
    facts.flow = GoodHostFacts();
    facts.sessions_closed = true;
    facts.sequence_in_force = 1;
    return facts;
}

WpdAgentCalibrationShot FakeShot(WpdAgentCapturePurpose purpose, const WpdAgentRecalibrationFacts& facts) {
    WpdAgentCalibrationShot shot;
    shot.purpose = purpose;
    shot.end = WpdAgentCalibrationShotEnd::complete;
    shot.registration_digest = facts.flow.registration_sha256;
    shot.condition_sha256 = facts.flow.condition_sha256;
    return shot;
}

// A desk with nothing but the reader of the mark: enough for every stage up to the job.
struct DeskRig {
    std::shared_ptr<RecalibrationMarkState> mark = std::make_shared<RecalibrationMarkState>(RecalibrationMarkState::checked);
    WpdAgentRecalibrationFacts facts = GoodFacts();
    std::unique_ptr<WpdAgentRecalibrationDesk> desk;
    DeskRig() : DeskRig(std::function<std::uint64_t()>{}) {}
    // `seed` gives the starts of flowSerial and outcomeId, for a scene that sets two desks side by side. Without it the desk draws them
    // itself, so the serials of two desks differ.
    explicit DeskRig(std::function<std::uint64_t()> seed) {
        WpdAgentRecalibrationBoundaries boundaries;
        auto shared = mark;
        boundaries.read_mark = [shared] { return *shared; };
        boundaries.seed = std::move(seed);
        desk = std::make_unique<WpdAgentRecalibrationDesk>(std::move(boundaries));
    }
    [[nodiscard]] std::uint32_t Serial() const { return desk->StateOf(facts).flow_serial; }
    bool Press(const RecalibrationFlowEvent& event) {
        const auto step = desk->Judge(event, facts);
        if (!step.accepted) return false;
        (void)desk->Adopt(step, facts);
        return true;
    }
    bool Open() { return Press(RecalibrationFlowEvent::Open()); }
    bool Shoot(RecalibrationShot shot) { return Press(RecalibrationFlowEvent::Shoot(shot, Serial())); }
    bool EndMatShot() { return desk->ShotEnded(FakeShot(WpdAgentCapturePurpose::calibration_mat, facts), facts); }
};

void RowsEqual(const json::JsonValue& sample, const std::vector<WpdAgentV3Row>& rows, const std::string& label) {
    Check(sample.array.size() == rows.size(), label + ": " + std::to_string(sample.array.size()) + " rows in the sample, " + std::to_string(rows.size()) + " made");
    for (std::size_t i = 0; i < sample.array.size() && i < rows.size(); ++i) {
        Check(At(sample.array[i], "kind").string == rows[i].kind, label + ": row " + std::to_string(i) + " has the sample's kind (" + At(sample.array[i], "kind").string + ")");
        Check(At(sample.array[i], "text").string == rows[i].text, label + ": row " + std::to_string(i) + " has the sample's sentence, byte for byte");
    }
}

// `entry_rows_only`: only the rows of the way in; otherwise the rows, the choices and the calibration in force.
void ExpectCalibrationLike(const std::string& sample_name, const WpdAgentV3Calibration& calibration, bool entry_rows_only) {
    const auto document = Fixture(sample_name + ".response.json");
    if (document.object.empty()) return;
    // The answer to `calibration` of v3: its payload is the calibration itself.
    Check(At(document, "resultCode").string == kWpdAgentV3ResultCalibration, sample_name + ": the sample is an answer to calibration");
    const auto& sample = At(document, "payload");
    const std::string label = sample_name + (entry_rows_only ? " (entry rows)" : "");
    if (entry_rows_only) {
        RowsEqual(At(sample, "entryRows"), calibration.entry_rows, label);
        return;
    }
    Check(At(sample, "phase").string == WpdAgentV3CalibrationPhaseName(calibration.phase), label + ": the stage");
    Check(At(sample, "busy").boolean == calibration.busy, label + ": busy");
    RowsEqual(At(sample, "rows"), calibration.rows, label + " rows");
    const auto& choices = At(sample, "choices").array;
    Check(choices.size() == calibration.choices.size(), label + ": the number of choices");
    for (std::size_t i = 0; i < choices.size() && i < calibration.choices.size(); ++i) {
        const auto& made = calibration.choices[i];
        Check(At(choices[i], "action").string == WpdAgentV3RecalibrationActionName(made.action), label + ": choice " + std::to_string(i) + " is the sample's action");
        Check(At(choices[i], "label").string == made.label, label + ": the label of choice " + std::to_string(i));
        Check(At(choices[i], "enabled").boolean == made.enabled, label + ": choice " + std::to_string(i) + " is enabled as in the sample");
        Check(At(choices[i], "reason").string == made.reason, label + ": the reason of choice " + std::to_string(i) + ", byte for byte");
        Check(At(choices[i], "safe").boolean == made.safe, label + ": choice " + std::to_string(i) + " is safe as in the sample");
    }
    const auto& in_force = At(sample, "inForce");
    Check((At(in_force, "sequence").kind == json::JsonKind::null_value) == !calibration.in_force.sequence.has_value(), label + ": the revision in force is there as in the sample");
    if (calibration.in_force.sequence && At(in_force, "sequence").kind != json::JsonKind::null_value)
        Check(At(in_force, "sequence").string == std::to_string(*calibration.in_force.sequence), label + ": the revision in force");
    Check(At(in_force, "mark").string == WpdAgentV3MarkName(calibration.in_force.mark), label + ": the mark in force");
    Check(At(in_force, "chip").string == calibration.in_force.chip, label + ": the chip");
    RowsEqual(At(in_force, "rows"), calibration.in_force.rows, label + " in force rows");
    // None of these stages has an outcome or a suggestion, in the sample and in the agent's words alike.
    Check((At(sample, "outcome").kind == json::JsonKind::null_value) == !calibration.outcome.has_value(), label + ": an outcome as in the sample");
    Check((At(sample, "suggest").kind == json::JsonKind::null_value) == !calibration.suggest.has_value(), label + ": a suggestion as in the sample");
}

RecalibrationMarkState MarkOfWord(const std::string& word) {
    for (const auto state : {RecalibrationMarkState::checked, RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met,
             RecalibrationMarkState::unknown, RecalibrationMarkState::not_calibrated})
        if (RecalibrationMarkStateCode(state) == word) return state;
    return RecalibrationMarkState::unknown;
}

// What the sample says about the revision and the mark in force, given to the desk as the host gives them.
void ApplyInForceOf(const std::string& sample_name, DeskRig& rig) {
    const auto document = Fixture(sample_name + ".response.json");
    if (document.object.empty()) return;
    const auto& in_force = At(At(document, "payload"), "inForce");
    if (At(in_force, "sequence").kind == json::JsonKind::null_value) {
        rig.facts.sequence_in_force.reset();
        rig.facts.flow.condition_available = false;
    } else {
        rig.facts.sequence_in_force = static_cast<std::uint32_t>(std::stoul(At(in_force, "sequence").string));
    }
    *rig.mark = MarkOfWord(At(in_force, "mark").string);
    rig.desk->RefreshMark(rig.facts.flow.condition_sha256);
}

void TestDeskSentencesAgainstSamples() {
    for (const char* name : {"calibration-state-idle-in-force-unknown", "calibration-state-idle-in-force-line-not-met", "calibration-state-idle-in-force-not-calibrated"}) {
        DeskRig rig;   // idle: the revision and the mark in force
        ApplyInForceOf(name, rig);
        ExpectCalibrationLike(name, rig.desk->StateOf(rig.facts), false);
    }
    {   // the guide
        DeskRig rig;
        ApplyInForceOf("calibration-state-guide", rig);
        Check(rig.Open(), "the guide: the way in is open");
        ExpectCalibrationLike("calibration-state-guide", rig.desk->StateOf(rig.facts), false);
    }
    {   // the guide with a stop standing
        DeskRig rig;
        ApplyInForceOf("calibration-state-guide-hold", rig);
        Check(rig.Open(), "the guide with a hold: the way in is open");
        rig.facts.flow.camera_hold = true;
        ExpectCalibrationLike("calibration-state-guide-hold", rig.desk->StateOf(rig.facts), false);
    }
    {   // the guide with no condition read: the way in is open (the refusal comes with the shot)
        DeskRig rig;
        Check(rig.Open(), "the way in is open before the condition is looked for");
        ApplyInForceOf("calibration-state-guide-no-condition", rig);
        ExpectCalibrationLike("calibration-state-guide-no-condition", rig.desk->StateOf(rig.facts), false);
    }
    {   // the first shot, the wait for the drawing, the second shot
        DeskRig rig;
        ApplyInForceOf("calibration-state-capturing-mat", rig);
        Check(rig.Open() && rig.Shoot(RecalibrationShot::mat), "the mat shot is taken from the guide");
        ExpectCalibrationLike("calibration-state-capturing-mat", rig.desk->StateOf(rig.facts), false);
        Check(rig.EndMatShot() && rig.desk->Phase() == RecalibrationPhase::awaiting_drawing, "a mat shot that ends whole asks for Live and waits for the drawing");
        ExpectCalibrationLike("calibration-state-awaiting-drawing", rig.desk->StateOf(rig.facts), false);
        Check(rig.Shoot(RecalibrationShot::drawing), "the drawing's shot is taken from the wait");
        ExpectCalibrationLike("calibration-state-capturing-drawing", rig.desk->StateOf(rig.facts), false);
    }
    {   // the wait for the drawing with Live stopped by the body's limit
        DeskRig rig;
        ApplyInForceOf("calibration-state-awaiting-drawing-live-stopped", rig);
        Check(rig.Open() && rig.Shoot(RecalibrationShot::mat) && rig.EndMatShot(), "the wait for the drawing is reached");
        rig.facts.flow.live_running = false;
        ExpectCalibrationLike("calibration-state-awaiting-drawing-live-stopped", rig.desk->StateOf(rig.facts), false);
    }
    {   // the mat's shot that failed: back to idle with the failure's rows at the head, and Live not started again (the person starts it)
        // The rows are compared with the sample in kind, sentence and number (RowsEqual). The sample's first row is the calibration's sentence
        // that the shot could not be taken; the rows after it are the reasons that the capture's failed result gave, which the desk is given
        // here as the capture gives them (the expectation is the sample's, not the desk's). The kind of every row is warning, as the V3
        // document says of a failed shot and as the desk makes it; a sample that still says notice makes this scene fail until the sample
        // is put right (M5 of the reading of K6b).
        const std::string name = "calibration-state-idle-mat-failed";
        DeskRig rig;
        ApplyInForceOf(name, rig);
        const auto document = Fixture(name + ".response.json");
        std::vector<WpdAgentV3Row> reasons;
        if (!document.object.empty()) {
            const auto& sample_rows = At(At(document, "payload"), "rows").array;
            Check(!sample_rows.empty(), name + ": the sample has the row of the failed shot");
            for (std::size_t i = 1; i < sample_rows.size(); ++i)
                reasons.push_back(WpdAgentV3Row{At(sample_rows[i], "kind").string, At(sample_rows[i], "text").string});
        }
        Check(rig.Open() && rig.Shoot(RecalibrationShot::mat), "the mat shot that will fail is taken from the guide");
        auto shot = FakeShot(WpdAgentCapturePurpose::calibration_mat, rig.facts);
        shot.end = WpdAgentCalibrationShotEnd::failed;
        Check(!rig.desk->ShotEnded(shot, rig.facts, reasons), "a failed mat shot does not ask for Live");
        Check(rig.desk->Phase() == RecalibrationPhase::idle, "a failed mat shot ends the flow");
        rig.facts.flow.live_running = false;
        ExpectCalibrationLike(name, rig.desk->StateOf(rig.facts), false);
    }
}

// The rows of the way in against the samples: a fixed-condition position and a condition that is there have three rows; a hand-moved
// position has a fourth, `handReset`; no condition has the first row and one warning. The host says whether the position was set by hand
// (position_set_by_hand, which the session takes from the source of the position); a desk that is not told has no hand position.
void TestEntryRowsAgainstSamples() {
    {
        DeskRig rig;
        ExpectCalibrationLike("calibration-state-guide", rig.desk->StateOf(rig.facts), true);
    }
    {   // a position set by hand: the fourth row, and nothing else changes
        DeskRig rig;
        rig.facts.position_set_by_hand = true;
        ExpectCalibrationLike("calibration-state-guide-manual", rig.desk->StateOf(rig.facts), true);
        const auto rows = rig.desk->StateOf(rig.facts).entry_rows;
        Check(!rows.empty() && rows.back().kind == RecalibrationRowKindCode(RecalibrationRowKind::hand_reset) && rows.back().text == RecalibrationHandResetText(),
            "the hand position's row is the last of the rows of the way in, in the shared sentence");
        rig.facts.position_set_by_hand = false;
        Check(rig.desk->StateOf(rig.facts).entry_rows.size() + 1 == rows.size(), "the same desk without the hand position has one row less");
    }
    {
        DeskRig rig;
        rig.facts.flow.condition_available = false;
        rig.facts.sequence_in_force.reset();
        ExpectCalibrationLike("calibration-state-guide-no-condition", rig.desk->StateOf(rig.facts), true);
    }
    {   // without a condition there is nothing to reset: a hand position does not add its row to the first row and the warning
        DeskRig rig;
        rig.facts.flow.condition_available = false;
        rig.facts.sequence_in_force.reset();
        rig.facts.position_set_by_hand = true;
        ExpectCalibrationLike("calibration-state-guide-no-condition", rig.desk->StateOf(rig.facts), true);
    }
}

// #426: a shot that did not fail can come with rows too: the warning that it was taken with Live View stopped and closed first (the focus
// may have moved). The desk puts them at the head of its rows as warnings, in the sentence it was given, until the next press is taken. A
// shot without rows adds nothing, and the flow goes on the same either way.
void TestWarningRowsOfAShotThatDidNotFail() {
    std::vector<capture_stage_text::Row> made{capture_stage_text::DescribeLiveClosedCapture()};
    capture_stage_text::AdaptRowsToCalibrationShotDraft(made);
    const std::string sentence = made.front().text;
    Check(!sentence.empty() && sentence.find("［撮り直す］") == std::string::npos && sentence.find("［撮影］") == std::string::npos,
        "the warning of a calibration shot names no button of the capture screen");
    // The two desks start at the same serials, so that the serial after the shot can be compared between them.
    const auto same_start = [] { return std::uint64_t{41}; };
    DeskRig plain(same_start), warned(same_start);
    Check(plain.Serial() == warned.Serial(), "the two desks start at the same serial");
    Check(plain.Open() && plain.Shoot(RecalibrationShot::mat) && plain.EndMatShot(), "the mat shot without rows ends");
    Check(warned.Open() && warned.Shoot(RecalibrationShot::mat), "the mat shot that ends with a warning is taken");
    const bool resumed = warned.desk->ShotEnded(FakeShot(WpdAgentCapturePurpose::calibration_mat, warned.facts), warned.facts,
        {WpdAgentV3Row{std::string(capture_stage_text::kLiveClosedCaptureRowKind), sentence}});
    Check(resumed, "a shot with a warning asks for Live as a shot without one");
    Check(warned.desk->Phase() == plain.desk->Phase() && warned.Serial() == plain.Serial(), "the flow goes on the same with the warning");
    const auto plain_rows = plain.desk->StateOf(plain.facts).rows;
    const auto rows = warned.desk->StateOf(warned.facts).rows;
    Check(rows.size() == plain_rows.size() + 1, "the warning is one row more than the rows of a shot without it");
    Check(!rows.empty() && rows.front().kind == RecalibrationRowKindCode(RecalibrationRowKind::warning) && rows.front().text == sentence,
        "the warning is the first row, of the kind warning, in the sentence the capture gave");
    bool rest_alike = rows.size() == plain_rows.size() + 1;
    for (std::size_t i = 0; rest_alike && i < plain_rows.size(); ++i)
        rest_alike = rows[i + 1].kind == plain_rows[i].kind && rows[i + 1].text == plain_rows[i].text;
    Check(rest_alike, "the rows after the warning are the rows of a shot without it");
    Check(warned.desk->StateOf(warned.facts).rows.size() == rows.size(), "the warning stays while nothing is pressed");
    Check(warned.Shoot(RecalibrationShot::drawing), "the next press is taken");
    const auto after = warned.desk->StateOf(warned.facts).rows;
    Check(std::none_of(after.begin(), after.end(), [&](const WpdAgentV3Row& row) { return row.text == sentence; }),
        "the warning goes when the next press is taken");
}

// #464 H-3: a placement whose bodies are turned one by an odd and one by an even count of quarter turns is calibrated like any other (the wide
// search cuts two windows of one size from the two pictures), so the way in warns of nothing for it: its rows are the rows of the samples, byte for
// byte, as for a placement whose turns are alike and for a desk that is not told the placement. The way in stays open and the shot of the mat is taken.
void TestEntryRowsOfTurnsThatDiffer() {
    namespace m2e = a0::m2::experimental;
    const auto placed = [](m2e::RigBody left, int left_turns, int right_turns) {
        return m2e::RigPlacement{m2e::PlacedCamera{left, m2e::QuarterTurns::Check(left_turns)},
            m2e::PlacedCamera{m2e::OtherBody(left), m2e::QuarterTurns::Check(right_turns)}};
    };
    const auto warning_kind = std::string(RecalibrationRowKindCode(RecalibrationRowKind::warning));
    const auto same_rows = [](const std::vector<WpdAgentV3Row>& a, const std::vector<WpdAgentV3Row>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (a[i].kind != b[i].kind || a[i].text != b[i].text) return false;
        return true;
    };
    DeskRig plain;
    const auto sample = plain.desk->StateOf(plain.facts).entry_rows;
    DeskRig plain_hand;
    plain_hand.facts.position_set_by_hand = true;
    const auto sample_hand = plain_hand.desk->StateOf(plain_hand.facts).entry_rows;
    // Turns that differ in parity (A on the left or B on the left), and turns that are alike: the same rows, with or without a hand position.
    for (const auto& placement : {placed(m2e::RigBody::cam_a, 1, 0), placed(m2e::RigBody::cam_a, 0, 3), placed(m2e::RigBody::cam_b, 2, 1),
             placed(m2e::RigBody::cam_b, 3, 2), placed(m2e::RigBody::cam_a, 2, 2), placed(m2e::RigBody::cam_a, 1, 3), placed(m2e::RigBody::cam_b, 0, 0),
             placed(m2e::RigBody::cam_b, 1, 1), m2e::RigPlacement{}}) {
        DeskRig rig;
        rig.facts.placement = placement;
        const auto rows = rig.desk->StateOf(rig.facts).entry_rows;
        Check(same_rows(rows, sample), "a placement: the rows of the way in are the sample's, with no warning of its turns");
        Check(std::ranges::count_if(rows, [&](const WpdAgentV3Row& row) { return row.kind == warning_kind; }) ==
                std::ranges::count_if(sample, [&](const WpdAgentV3Row& row) { return row.kind == warning_kind; }),
            "a placement: no warning row more than the sample has");
        ExpectCalibrationLike("calibration-state-guide", rig.desk->StateOf(rig.facts), true);
        // The way in is open and the shot of the mat is taken.
        Check(rig.Open() && rig.Shoot(RecalibrationShot::mat), "a placement: the way in and the mat shot are not refused");
        DeskRig manual;
        manual.facts.placement = placement;
        manual.facts.position_set_by_hand = true;
        Check(same_rows(manual.desk->StateOf(manual.facts).entry_rows, sample_hand), "a placement with a hand position: the sample's rows");
    }
    // Without a condition the way in has its own warning and nothing that needs a condition, whatever the placement.
    {
        DeskRig rig;
        rig.facts.placement = placed(m2e::RigBody::cam_a, 1, 0);
        rig.facts.flow.condition_available = false;
        rig.facts.sequence_in_force.reset();
        ExpectCalibrationLike("calibration-state-guide-no-condition", rig.desk->StateOf(rig.facts), true);
    }
}

// The sentence under a composite made on an unchecked calibration is one function for the development window and the agent: the same
// words for the three unchecked states (`unknown` included), and none for a checked calibration or one that no one made.
void TestComposedOnUncheckedRowIsShared() {
    const auto unchecked = RecalibrationComposedOnUncheckedRow(RecalibrationMarkState::unchecked);
    Check(unchecked.has_value() && !unchecked->empty(), "a composite made on an unchecked calibration has its sentence");
    for (const auto state : {RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met, RecalibrationMarkState::unknown})
        Check(RecalibrationMarkIsUnchecked(state) && RecalibrationComposedOnUncheckedRow(state) == unchecked,
            std::string("the same sentence for the state ") + std::string(RecalibrationMarkStateCode(state)));
    for (const auto state : {RecalibrationMarkState::checked, RecalibrationMarkState::not_calibrated})
        Check(!RecalibrationMarkIsUnchecked(state) && !RecalibrationComposedOnUncheckedRow(state).has_value(),
            std::string("no sentence for the state ") + std::string(RecalibrationMarkStateCode(state)));
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 3. The job through the window's sink and through the agent's sink
// ---------------------------------------------------------------------------------------------------------------------------------
namespace gate = a0::m2::experimental::registration_gate;

rs::RecordRun MakeRun(const Sandbox& sandbox, unsigned number) {
    static std::set<std::string> ensured;
    const auto root = rs::TrustedRecordRoot::ForKnownFolder();
    if (ensured.insert(sandbox.Base().string()).second) (void)rs::EnsureRootFolders(root);
    const auto id = rs::RunId::Check("run-1700000000000-" + std::to_string(number));
    if (!id) throw std::runtime_error("test run id");
    return rs::RecordRun::CreateExclusive(root, *id);
}

struct JobScene {
    std::string name;
    Fake mode;
    bool rendered;     // the real computation on rendered pictures
    bool stop;         // the stop is asked for when the first stage ends
    bool lower_limit;  // the revision in force carries the lower limit of the correction from the photos
};

struct JobRun {
    RecalibrationJobOutcome outcome;
    std::vector<std::string> log;
    fs::path staging;
};

RecalibrationJobRequest SceneRequest(const JobScene& scene, const fs::path& settings, const ps::Frames& frames, const std::string& pair_id,
    const fs::path& staging, std::stop_source& source) {
    auto request = JobRequest(settings, frames, pair_id, staging, scene.rendered ? RecalibrationComputation{} : FakeComputation(scene.mode));
    if (scene.rendered) request.thread_count = 4;
    if (scene.stop) {
        request.stop = source.get_token();
        request.on_stage = [&source](RecalibrationStage stage, double) {
            if (stage == RecalibrationStage::decode) source.request_stop();
        };
    }
    return request;
}

bool SameFindings(const std::vector<RecalibrationFinding>& a, const std::vector<RecalibrationFinding>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].klass != b[i].klass || a[i].code != b[i].code || a[i].reason != b[i].reason) return false;
    return true;
}

// A log line with the number of each clock value (at_s=, total_s= and name_ms=, the way the job and the review report the time of a stage) replaced by
// T. A value is a word of the line, cut at the next space.
std::string MaskClockValues(const std::string& line) {
    std::string masked;
    std::size_t begin = 0;
    while (begin <= line.size()) {
        auto end = line.find(' ', begin);
        if (end == std::string::npos) end = line.size();
        const auto word = line.substr(begin, end - begin);
        const auto equals = word.find('=');
        const auto key = equals == std::string::npos ? std::string{} : word.substr(0, equals);
        const bool clock = key == "at_s" || key == "total_s" || (key.size() > 3 && key.ends_with("_ms"));
        masked += clock ? key + "=T" : word;
        if (end < line.size()) masked += ' ';
        begin = end + 1;
    }
    return masked;
}

void CompareJobRuns(const std::string& label, const JobRun& window, const JobRun& agent) {
    const auto& w = window.outcome;
    const auto& a = agent.outcome;
    Check(w.verdict == a.verdict && w.ready == a.ready, label + ": the same verdict (" + std::string(RecalibrationVerdictCode(w.verdict)) + " / " + std::string(RecalibrationVerdictCode(a.verdict)) + ")");
    Check(SameFindings(w.findings, a.findings), label + ": the same findings, with the same codes and reasons");
    Check(w.screen_lines == a.screen_lines, label + ": the same lines of the screen, byte for byte");
    Check(w.pair_id == a.pair_id && w.parent_sha256 == a.parent_sha256 && w.sequence == a.sequence, label + ": the same pair, parent and sequence");
    Check(w.candidate.has_value() == a.candidate.has_value(), label + ": a candidate in both or in neither");
    if (w.candidate && a.candidate) {
        Check(w.candidate->text == a.candidate->text && w.candidate->sha256 == a.candidate->sha256, label + ": the same candidate text and SHA-256");
        Check(w.candidate->profile_bytes == a.candidate->profile_bytes && w.candidate->profile_name == a.candidate->profile_name, label + ": the same profile bytes and name");
    }
    Check(w.thumbnail.width == a.thumbnail.width && w.thumbnail.height == a.thumbnail.height && w.thumbnail.bgr == a.thumbnail.bgr, label + ": the same thumbnail, pixel for pixel");
    // The log: the agent's sink cuts a SHA-256 to its first 8 digits (the window's sink does not), so the window's lines are cut by the same function.
    // The lines say how long a stage took (at_s, total_s and every name_ms: the clock of each run); the number of such a value is not compared, and
    // the rest of the line is.
    std::vector<std::string> window_log, agent_log;
    for (const auto& line : window.log) window_log.push_back(MaskClockValues(wpd_agent_recalibration_desk_detail::TagHashes(line)));
    for (const auto& line : agent.log) agent_log.push_back(MaskClockValues(line));
    Check(window_log == agent_log, label + ": the same log lines, with a hash given as 8 digits in the agent's");
    for (const auto& line : agent.log) Check(line.find(agent.staging.string()) == std::string::npos, label + ": a log line names no path");
    // The record on disk: the same names, and the same bytes of every file that holds no place; the sample composite as the review writer made it.
    const auto window_files = Files(window.staging);
    const auto agent_files = Files(agent.staging);
    std::set<std::string> window_names, agent_names;
    for (const auto& [name, bytes] : window_files) window_names.insert(name);
    for (const auto& [name, bytes] : agent_files) agent_names.insert(name);
    Check(window_names == agent_names, label + ": the same files are written, and no other");
    for (const auto& [name, bytes] : window_files) {
        const auto found = agent_files.find(name);
        if (found == agent_files.end()) continue;
        if (name.ends_with("uncalibrated-review.json")) continue;   // names the folder it is in; compared by what it says below
        Check(found->second == bytes, label + ": the same bytes in " + name);
    }
    const auto review_name = fs::path("review") / "uncalibrated-review.json";
    if (Exists(window.staging / review_name) && Exists(agent.staging / review_name)) {
        const auto saved_window = m2e::LoadSavedStillReview(window.staging / review_name);
        const auto saved_agent = m2e::LoadSavedStillReview(agent.staging / review_name);
        Check(saved_window.jpeg_sha256 == saved_agent.jpeg_sha256 && saved_window.jpeg_bytes == saved_agent.jpeg_bytes &&
            saved_window.width == saved_agent.width && saved_window.height == saved_agent.height && saved_window.pair_id == saved_agent.pair_id,
            label + ": the sample composite is the same JPEG");
    }
}

// The window's folder sink, with the folder of the sample made the way the Agent's sink makes it. This program links the still review writer that
// takes a folder that is there and empty (a0_m2_still_review_folder_existing, src/m2/still_review_folder_existing.cpp, taken in by commit 5ac3b4c9),
// as the camera program does; the window's folder sink only names the place of the sample (RecalibrationFolderSink::SampleReviewFolder) and leaves
// the making of it to the writer that the development window links (a0_m2_still_review_folder_reserve), which cannot be linked here as well. So the
// folder is made here, empty, where the window's writer would have made it; everything else is the window's sink.
class WindowSinkWithReservedReview final : public RecalibrationRecordSink {
public:
    explicit WindowSinkWithReservedReview(fs::path staging) : inner_(std::move(staging)) {}
    bool CreateStaging() override { return inner_.CreateStaging(); }
    void WriteRecord(std::string_view name, const std::vector<std::uint8_t>& bytes) override { inner_.WriteRecord(name, bytes); }
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const fs::path& original_a, const fs::path& original_b) override {
        return inner_.SampleOriginals(original_a, original_b);
    }
    fs::path SampleReviewFolder() override {
        const auto folder = inner_.SampleReviewFolder();
        if (!fs::create_directory(folder)) throw std::runtime_error("the folder of the sample is there already");
        return folder;
    }
    void Log(std::string line) override { inner_.Log(std::move(line)); }
    std::vector<std::string> TakeLog() { return inner_.TakeLog(); }

private:
    RecalibrationFolderSink inner_;
};

// Runs one scene through both sinks. Returns the agent's outcome (for the confirmation scenes) when a candidate was made.
std::optional<RecalibrationJobOutcome> RunJobScene(const Sandbox& sandbox, const JobScene& scene, const fs::path& settings, const ps::Frames& frames, unsigned run_number,
    std::vector<std::string>& summary) {
    const auto before = Snapshot(settings);
    const std::string pair_id = "run-1700000000000-" + std::to_string(run_number);
    JobRun window;
    {
        window.staging = sandbox.Root() / ("window-" + std::to_string(run_number));
        std::stop_source source;
        auto request = SceneRequest(scene, settings, frames, pair_id, window.staging, source);
        WindowSinkWithReservedReview sink(request.staging_folder);
        window.outcome = RunRecalibrationJobCore(request, sink);
        window.outcome.log_lines = sink.TakeLog();   // what RunRecalibrationJob does after the job
        window.log = window.outcome.log_lines;
    }
    Check(Snapshot(settings) == before, scene.name + ": the window's job leaves the settings folder as it was");
    JobRun agent;
    {
        const auto run = MakeRun(sandbox, run_number);
        agent.staging = run.Path() / "recalibration";
        std::stop_source source;
        auto request = SceneRequest(scene, settings, frames, pair_id, agent.staging, source);
        WpdAgentRecalibrationRecordSink sink(run, [&agent](std::string_view line) { agent.log.emplace_back(line); });
        agent.outcome = RunRecalibrationJobCore(request, sink);
        Check(agent.outcome.staging_folder == agent.staging, scene.name + ": the record is in recalibration under the run of the pair");
        Check(Exists(agent.staging / "review" / "uncalibrated-review.jpg") == Exists(window.staging / "review" / "uncalibrated-review.jpg"), scene.name + ": the sample composite is made where the window makes it, or in neither");
    }
    Check(Snapshot(settings) == before, scene.name + ": the agent's job leaves the settings folder as it was");
    CompareJobRuns(scene.name, window, agent);

    std::ostringstream line;
    line << scene.name << " verdict=" << RecalibrationVerdictCode(agent.outcome.verdict) << " findings=" << agent.outcome.findings.size()
         << " candidate=" << (agent.outcome.candidate ? agent.outcome.candidate->sha256 : std::string("none"));
    summary.push_back(line.str());
    if (agent.outcome.candidate) return agent.outcome;
    return std::nullopt;
}

// What the new revision carries over from the one it was made from.
void CheckCarriedFields(const std::string& label, const fs::path& settings, const RecalibrationJobOutcome& outcome) {
    const auto parent = Active(settings);
    Check(parent.has_value() && outcome.candidate.has_value(), label + ": a parent and a candidate");
    if (!parent || !outcome.candidate) return;
    const auto& from = parent->condition;
    const auto& to = outcome.candidate->condition;
    Check(from.registration.photo_correction.has_value() == to.registration.photo_correction.has_value(), label + ": the lower limit of the correction is carried when there, and not made when not");
    if (from.registration.photo_correction && to.registration.photo_correction)
        Check(std::memcmp(&from.registration.photo_correction->minimum_seam_difference_px, &to.registration.photo_correction->minimum_seam_difference_px, sizeof(double)) == 0,
            label + ": the lower limit is the same bit for bit");
    Check(std::memcmp(&from.seam_gate.limit_px, &to.seam_gate.limit_px, sizeof(double)) == 0 && std::memcmp(&from.seam_gate.guard_band_px, &to.seam_gate.guard_band_px, sizeof(double)) == 0,
        label + ": the seam gate's line and guard are the same bit for bit");
    Check(from.revision_rules.manual_adjustment_max_seam_px.has_value() == to.revision_rules.manual_adjustment_max_seam_px.has_value(), label + ": the rules of the revision are carried");
    Check(to.revision.sequence == from.revision.sequence + 1 && to.revision.change.kind == m2e::FixedCompositeRevisionKind::recalibrated, label + ": the next revision, of the kind recalibrated");
    Check(from.registration.apply_beyond_envelope == to.registration.apply_beyond_envelope && from.registration.limits.convergence_px == to.registration.limits.convergence_px, label + ": the ranges and limits are carried");
}

void TestJobThroughBothSinks(std::vector<std::string>& summary, std::vector<RecalibrationJobOutcome>& outcomes_for_confirmation) {
    const std::vector<JobScene> scenes{
        {"rendered pair, real computation", Fake::ready, true, false, true},
        {"stand-in, ready on a flat pair (unchecked)", Fake::ready, false, false, false},
        {"stand-in, ready, with the lower limit", Fake::ready, false, false, true},
        {"stand-in, the check of the new profile cannot be made", Fake::unchecked_profile, false, false, false},
        {"stand-in, seam displacement", Fake::displacement, false, false, false},
        {"stand-in, no overlap", Fake::no_overlap, false, false, false},
        {"stand-in, tilt beyond the range", Fake::tilt, false, false, false},
        {"stopped after the first stage", Fake::ready, false, true, false},
    };
    unsigned number = 100;
    bool seen_usable = false, seen_unverified = false, seen_unusable = false, seen_stopped = false;
    for (const auto& scene : scenes) {
        Sandbox sandbox;
        const auto settings = MakeSettingsIn(sandbox.Folder("settings"), scene.lower_limit);
        const auto frames = scene.rendered ? RenderedPair(sandbox.Folder("pair")) : ps::WriteFrames(sandbox.Folder("pair"), ps::Flat(128), ps::Flat(131));
        const auto outcome = RunJobScene(sandbox, scene, settings, frames, ++number, summary);
        if (!outcome && scene.mode == Fake::ready && !scene.stop) Check(false, scene.name + ": a candidate was made");
        if (outcome) {
            CheckCarriedFields(scene.name, settings, *outcome);
            outcomes_for_confirmation.push_back(*outcome);
        }
    }
    // The scenes that were asked for: a usable, an unchecked and an unusable result, and a stop.
    for (const auto& line : summary) {
        seen_usable = seen_usable || line.find("verdict=usable ") != std::string::npos;
        seen_unverified = seen_unverified || line.find("verdict=usable-unverified") != std::string::npos;
        seen_unusable = seen_unusable || line.find("verdict=unusable") != std::string::npos;
        seen_stopped = seen_stopped || line.find("stopped after") != std::string::npos;
    }
    Check(seen_usable, "a scene gave a usable calibration (the real computation on the rendered pair)");
    Check(seen_unverified, "a scene gave an unchecked calibration");
    Check(seen_unusable, "a scene gave an unusable calibration");
    Check(seen_stopped, "a scene was stopped");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 4. The confirmation through the window's sink and the agent's sink
// ---------------------------------------------------------------------------------------------------------------------------------
struct ConfirmVariant {
    std::string name;
    std::function<void(RecalibrationJobOutcome&)> change;
    bool acknowledge;
    bool twice;   // the same confirmation is asked a second time: the revision in force is not the parent any more
};

void CompareConfirmations(const std::string& label, const RecalibrationConfirmResult& w, const RecalibrationConfirmResult& a) {
    Check(w.written == a.written && w.unverified == a.unverified && w.reason == a.reason && w.message == a.message &&
        w.revision_sha256 == a.revision_sha256 && w.sequence == a.sequence, label + ": the same result (" + (w.reason.empty() ? std::string("written") : w.reason) + " / " + (a.reason.empty() ? std::string("written") : a.reason) + ")");
    Check(w.log_lines == a.log_lines, label + ": the same log lines");
}

// The SHA-256 of revision 1 of the settings folder that the scenes make without the lower limit (the bytes are the same every time).
std::string ParentOfPlainSettings() {
    Sandbox sandbox;
    const auto settings = MakeSettingsIn(sandbox.Folder("expected"), false);
    return Active(settings)->file_sha256;
}
// The first unchecked outcome with a candidate that was made from those settings.
const RecalibrationJobOutcome* PickUnchecked(const std::vector<RecalibrationJobOutcome>& outcomes) {
    const auto parent = ParentOfPlainSettings();
    for (const auto& outcome : outcomes)
        if (outcome.verdict == RecalibrationVerdict::usable_unverified && outcome.candidate && outcome.parent_sha256 == parent) return &outcome;
    return nullptr;
}

void TestConfirmThroughBothSinks(const std::vector<RecalibrationJobOutcome>& outcomes, std::vector<std::string>& summary) {
    const RecalibrationJobOutcome* base = PickUnchecked(outcomes);
    Check(base != nullptr, "an unchecked outcome with a candidate to confirm");
    if (!base) return;
    const std::vector<ConfirmVariant> variants{
        {"unchecked, acknowledged", [](RecalibrationJobOutcome&) {}, true, false},
        {"unchecked, not acknowledged", [](RecalibrationJobOutcome&) {}, false, false},
        {"usable", [](RecalibrationJobOutcome& o) {
             o.findings.clear();
             o.verdict = DecideVerdict(o.findings, kRecalibrationUnverifiedPolicy, true);
             o.ready = o.verdict != RecalibrationVerdict::unusable;
             o.screen_lines = RecalibrationScreenLines(o.verdict, o.findings, o.facts);
         }, false, false},
        {"seam line not met", [](RecalibrationJobOutcome& o) {
             o.findings = {RecalibrationFinding{FindingClass::unverified, "gate-line-not-met", {}}};
             o.facts.gate.known = true;
             o.facts.gate.state = gate::GateState::fail;
             o.facts.gate.cause = gate::GateCause::lift;
             o.facts.gate.maximum_px = 2.5;
             o.facts.gate.limit_px = 1.1;
             o.facts.gate.pitch_mm = 0.1;
             o.facts.gate.measured_share = 0.9;
             o.verdict = DecideVerdict(o.findings, kRecalibrationUnverifiedPolicy, true);
             o.ready = o.verdict != RecalibrationVerdict::unusable;
             o.screen_lines = RecalibrationScreenLines(o.verdict, o.findings, o.facts);
         }, true, false},
        {"unusable", [](RecalibrationJobOutcome& o) {
             o.verdict = RecalibrationVerdict::unusable;
             o.ready = false;
         }, true, false},
        {"the same confirmation twice", [](RecalibrationJobOutcome&) {}, true, true},
    };
    unsigned number = 200;
    for (const auto& variant : variants) {
        Sandbox sandbox;
        const auto initial = MakeSettingsIn(sandbox.Folder("initial"), false);
        // The outcome is the one of a settings folder like this one: the parent is revision 1 of the folder that the job read. The job of the
        // scene ran on its own folder, whose revision 1 is made with the same bytes, so its SHA-256 is the same; this is checked first.
        Check(Active(initial).has_value() && Active(initial)->file_sha256 == base->parent_sha256, variant.name + ": the settings made here are the ones the outcome was made from");
        const auto window_settings = sandbox.Folder("settings-window");
        fs::remove_all(window_settings);
        CopyFolder(initial, window_settings);
        const auto agent_settings = sandbox.Settings();
        fs::remove_all(agent_settings);
        CopyFolder(initial, agent_settings);

        auto outcome = *base;
        variant.change(outcome);
        RecalibrationConfirmOptions options;
        options.acknowledge_unverified = variant.acknowledge;

        const auto window_record = sandbox.Folder("window-record");
        auto window_outcome = outcome;
        window_outcome.staging_folder = window_record;
        const auto run = MakeRun(sandbox, ++number);
        {
            WpdAgentRecalibrationRecordSink record(run, nullptr);
            Check(record.CreateStaging(), variant.name + ": the record of the job is made before the confirmation");
        }
        const auto records = rs::TrustedRecordRoot::ForKnownFolder();
        const auto settings_root = rs::TrustedSettingsRoot::ForSameKnownFolder(records);
        const auto profile = rs::ProfileSha256::Check(outcome.candidate->condition.source.profile_file_sha256);
        Check(profile.has_value(), variant.name + ": the candidate's profile has a SHA-256");
        if (!profile) continue;

        const auto confirm_both = [&](RecalibrationConfirmResult& w, RecalibrationConfirmResult& a) {
            w = ConfirmRecalibration(window_outcome, window_settings, ps::Hash(), options);
            WpdAgentRecalibrationConfirmSink sink(settings_root, run, *profile, ps::Hash());
            a = RunRecalibrationConfirmCore(outcome, ps::Hash(), options, RecalibrationMarkWrite::keep, sink);
        };
        RecalibrationConfirmResult w, a;
        confirm_both(w, a);
        CompareConfirmations(variant.name, w, a);
        Check(Snapshot(window_settings) == Snapshot(agent_settings), variant.name + ": the settings folder is the same tree after it, byte for byte");
        if (w.written) {
            Check(Exists(agent_settings / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile->Str())) &&
                Exists(window_settings / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile->Str())), variant.name + ": both leave the mark of the profile");
            const auto kind = RecalibrationUnverifiedKindOf(outcome.verdict, outcome.findings);
            Check(ReadAll(agent_settings / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile->Str())) == FormatRecalibrationMark(profile->Str(), kind),
                variant.name + ": the mark says how the calibration was checked");
            Check(Exists(window_record / "confirmation.json") && Exists(run.Path() / "recalibration" / "confirmation.json") &&
                ReadAll(window_record / "confirmation.json") == ReadAll(run.Path() / "recalibration" / "confirmation.json"), variant.name + ": the same record of the confirmation, whichever the place");
            Check(Active(agent_settings).has_value() && Active(agent_settings)->condition.revision.sequence == 2, variant.name + ": revision 2 is in force");
        } else {
            Check(Snapshot(agent_settings) == Snapshot(initial) && !Exists(run.Path() / "recalibration" / "confirmation.json"), variant.name + ": a confirmation that is refused writes nothing");
        }
        if (variant.twice) {
            const auto after_first = Snapshot(agent_settings);
            RecalibrationConfirmResult w2, a2;
            confirm_both(w2, a2);
            CompareConfirmations(variant.name + " (second)", w2, a2);
            Check(!a2.written && a2.reason == "condition-changed" && Snapshot(agent_settings) == after_first, variant.name + ": the second confirmation is refused, and writes nothing");
            Check(Snapshot(window_settings) == Snapshot(agent_settings), variant.name + ": still the same tree after the second");
        }
        summary.push_back("confirm " + variant.name + " written=" + (w.written ? "1" : "0") + " reason=" + w.reason);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 5. The mark that the shared reader answers (the scenes of the design)
// ---------------------------------------------------------------------------------------------------------------------------------
struct World {
    std::unique_ptr<Sandbox> sandbox = std::make_unique<Sandbox>();
    fs::path settings, earlier;
    std::string profile_sha, mark_name, record;   // `record`: the bytes of the confirmation record that the agent kept
    std::optional<RecalibrationJobOutcome> outcome;
};

// A settings folder (the agent's place in the temporary folder) in which `outcome` was confirmed through the agent's sinks, or not confirmed at all.
World MakeWorld(const RecalibrationJobOutcome* outcome, bool acknowledge, unsigned run_number, const std::function<void(RecalibrationJobOutcome&)>& change = {}) {
    World world;
    world.settings = MakeSettingsIn(world.sandbox->Settings(), false);
    world.earlier = world.sandbox->Root() / "earlier-records";
    if (!outcome) return world;
    auto changed = *outcome;
    if (change) change(changed);
    world.outcome = changed;
    world.profile_sha = changed.candidate->condition.source.profile_file_sha256;
    world.mark_name = *RecalibrationMarkFileName(world.profile_sha);
    const auto run = MakeRun(*world.sandbox, run_number);
    {
        WpdAgentRecalibrationRecordSink record(run, nullptr);
        (void)record.CreateStaging();
    }
    const auto records = rs::TrustedRecordRoot::ForKnownFolder();
    WpdAgentRecalibrationConfirmSink sink(rs::TrustedSettingsRoot::ForSameKnownFolder(records), run, *rs::ProfileSha256::Check(world.profile_sha), ps::Hash());
    RecalibrationConfirmOptions options;
    options.acknowledge_unverified = acknowledge;
    const auto result = RunRecalibrationConfirmCore(changed, ps::Hash(), options, RecalibrationMarkWrite::keep, sink);
    Check(result.written, "the world of a confirmed calibration is made (" + result.reason + ")");
    world.record = ReadAll(run.Path() / "recalibration" / "confirmation.json");
    return world;
}

RecalibrationMarkState ReadMarkOf(const World& world) { return ReadRecalibrationMarkFromFolders(world.settings, world.earlier, ps::Hash()); }

void ExpectMark(const std::string& label, RecalibrationMarkState expected, const World& world) {
    const auto got = ReadMarkOf(world);
    Check(got == expected, label + ": the reader answers " + std::string(RecalibrationMarkStateCode(expected)) + " (got " + std::string(RecalibrationMarkStateCode(got)) + ")");
}

void TestMarkReader(const RecalibrationJobOutcome& base) {
    const auto usable = [](RecalibrationJobOutcome& o) {
        o.findings.clear();
        o.verdict = DecideVerdict(o.findings, kRecalibrationUnverifiedPolicy, true);
        o.ready = true;
        o.screen_lines = RecalibrationScreenLines(o.verdict, o.findings, o.facts);
    };
    const auto line_not_met = [](RecalibrationJobOutcome& o) {
        o.findings = {RecalibrationFinding{FindingClass::unverified, "gate-line-not-met", {}}};
        o.facts.gate.known = true;
        o.facts.gate.state = gate::GateState::fail;
        o.facts.gate.cause = gate::GateCause::lift;
        o.facts.gate.maximum_px = 2.5;
        o.facts.gate.limit_px = 1.1;
        o.facts.gate.pitch_mm = 0.1;
        o.facts.gate.measured_share = 0.9;
        o.verdict = DecideVerdict(o.findings, kRecalibrationUnverifiedPolicy, true);
        o.ready = true;
        o.screen_lines = RecalibrationScreenLines(o.verdict, o.findings, o.facts);
    };
    {   // 10: a calibration of a technician (created): no calibration of this lane, and nothing is said
        const auto world = MakeWorld(nullptr, false, 300);
        ExpectMark("created", RecalibrationMarkState::not_calibrated, world);
    }
    unsigned number = 310;
    auto unchecked = MakeWorld(&base, true, ++number);
    ExpectMark("confirmed unchecked", RecalibrationMarkState::unchecked, unchecked);
    {
        auto world = MakeWorld(&base, true, ++number, usable);
        ExpectMark("11: confirmed checked", RecalibrationMarkState::checked, world);
        // 8: the window's earlier record says it was checked, and there is no mark
        fs::remove_all(world.settings / std::string(kRecalibrationMarkFolderName));
        ExpectMark("4: no mark and no earlier record", RecalibrationMarkState::unknown, world);
        PlaceFile(world.earlier / "run-1700000000000-1" / "recalibration" / "confirmation.json", world.record);
        ExpectMark("8: the earlier record says checked", RecalibrationMarkState::checked, world);
    }
    {
        auto world = MakeWorld(&base, true, ++number, line_not_met);
        ExpectMark("confirmed with the seam line not met", RecalibrationMarkState::line_not_met, world);
    }
    {   // 1: a hand adjustment on top of an unchecked calibration keeps the answer; 3: and on top of one that did not reach the line
        for (const bool line : {false, true}) {
            auto world = MakeWorld(&base, true, ++number, line ? std::function<void(RecalibrationJobOutcome&)>(line_not_met) : std::function<void(RecalibrationJobOutcome&)>{});
            try {
                auto adjusted = world.outcome->candidate->condition;
                adjusted.revision.sequence = 3;
                adjusted.revision.parent_sha256 = world.outcome->candidate->sha256;
                // A revision of the kind manual_adjustment carries the entered values and the largest seam displacement, and no member of
                // another kind (fixed_composite_condition_v3.cpp, ValidateChange); the members of the recalibration that it was copied from go.
                adjusted.revision.change = {};
                adjusted.revision.change.kind = m2e::FixedCompositeRevisionKind::manual_adjustment;
                adjusted.revision.change.entered = m2e::FixedCompositeRevisionChangeV3::Entered{1, 0, 0};
                adjusted.revision.change.maximum_seam_displacement_px = 1;
                m2e::WriteFixedCompositeConditionV3(world.settings / std::string(m2e::kFixedCompositeRevisionFolderName), adjusted);
                Check(Active(world.settings) && Active(world.settings)->condition.revision.sequence == 3, "the hand adjustment is the revision in force");
                ExpectMark(line ? "3: a hand adjustment after a line not met" : "1: a hand adjustment after an unchecked calibration",
                    line ? RecalibrationMarkState::line_not_met : RecalibrationMarkState::unchecked, world);
            } catch (const std::exception& error) {
                Check(false, std::string("the scene of a hand adjustment could not be made: ") + error.what());
            }
        }
    }
    {   // 4, 5, 6, 12, 7, 9: the mark that cannot be read, and the earlier records
        const std::string good_mark = FormatRecalibrationMark(unchecked.profile_sha, RecalibrationUnverifiedKind::unchecked);
        const auto marks = unchecked.settings / std::string(kRecalibrationMarkFolderName);
        const auto file = marks / unchecked.mark_name;
        Check(ReadAll(file) == good_mark, "the mark that the confirmation placed is the format's bytes");
        const auto variant = [&](const std::string& label, RecalibrationMarkState expected, const std::function<void(const fs::path& settings, const fs::path& earlier)>& change) {
            const auto copy_root = unchecked.sandbox->Root() / ("variant-" + std::to_string(++number));
            fs::create_directories(copy_root);   // the copy of a folder makes its last folder only, so the one above it has to be there
            World copy;
            copy.settings = copy_root / "phase0";
            copy.earlier = copy_root / "earlier";
            CopyFolder(unchecked.settings, copy.settings);
            change(copy.settings, copy.earlier);
            ExpectMark(label, expected, copy);
        };
        const std::string name = unchecked.mark_name;
        const std::string folder(kRecalibrationMarkFolderName);
        variant("4: the folder of the marks is gone", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) { fs::remove_all(s / folder); });
        variant("5: a mark of 0 bytes", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) { PlaceFile(s / folder / name, ""); });
        variant("5: a mark that stops half way", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) { PlaceFile(s / folder / name, good_mark.substr(0, good_mark.size() / 2)); });
        variant("5: a mark of another schema", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            auto text = good_mark;
            text.replace(text.find("recalibration-mark.v1"), 21, "recalibration-mark.v2");
            PlaceFile(s / folder / name, text);
        });
        variant("5: a mark of another profile", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            PlaceFile(s / folder / name, FormatRecalibrationMark(std::string(64, 'e'), RecalibrationUnverifiedKind::none));
        });
        variant("6: a mark whose profile has the same first 16 digits only", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            auto other = unchecked.profile_sha;
            other[63] = other[63] == 'a' ? 'b' : 'a';
            PlaceFile(s / folder / name, FormatRecalibrationMark(other, RecalibrationUnverifiedKind::none));
        });
        variant("5: a mark larger than a record may be", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            PlaceFile(s / folder / name, good_mark + std::string(kMaximumRecalibrationMarkBytes, ' '));
        });
        variant("5: the folder of the marks is a file", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            fs::remove_all(s / folder);
            PlaceFile(s / folder, "not a folder");
        });
        variant("5: the mark is a folder", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            fs::remove(s / folder / name);
            fs::create_directories(s / folder / name);
        });
        variant("12: only a .partial of the mark", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path&) {
            fs::remove(s / folder / name);
            PlaceFile(s / folder / (name + ".0123456789abcdef.partial"), good_mark);
        });
        variant("7: no mark, the earlier record says unchecked", RecalibrationMarkState::unchecked, [&](const fs::path& s, const fs::path& earlier) {
            fs::remove_all(s / folder);
            PlaceFile(earlier / "run-1700000000000-1" / "recalibration" / "confirmation.json", unchecked.record);
        });
        variant("9: the earlier record is more than 4 KiB", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path& earlier) {
            fs::remove_all(s / folder);
            PlaceFile(earlier / "run-1700000000000-1" / "recalibration" / "confirmation.json", unchecked.record + std::string(4096, ' '));
        });
        variant("9: the earlier record is outside the newest 200 runs", RecalibrationMarkState::unknown, [&](const fs::path& s, const fs::path& earlier) {
            fs::remove_all(s / folder);
            PlaceFile(earlier / "run-1700000000000-1" / "recalibration" / "confirmation.json", unchecked.record);
            for (int i = 0; i < 200; ++i) {
                char text[32];
                std::snprintf(text, sizeof text, "z-%04d", i);
                fs::create_directories(earlier / text);
            }
        });
        variant("13: stopped half way: the mark and the copy of the profile are there and the revision is not", RecalibrationMarkState::not_calibrated,
            [&](const fs::path& s, const fs::path&) {
                fs::remove(s / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(2));
            });
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 6. The desk through its whole way, on the agent's sinks (what is written, when, and what the composite after the decision is)
// ---------------------------------------------------------------------------------------------------------------------------------
// What the desk's ticks gave. A tick has no verified report: a calibration composite is never given to the live view (R0 5.2,
// ShouldApplyVerifiedReview), so there is nothing of it to keep here.
struct Ticks {
    int resume_live = 0;
    std::optional<std::pair<WpdAgentV3Result, WpdAgentCapturePurpose>> composed;
    bool condition_written = false;
    // #304: a revision was written or may have been placed (the session reads the condition again exactly then).
    bool condition_may_be_written = false;
};

// A position that a person moved by hand, as the live view holds it when a shot is asked for: the base pose of the condition moved 0.5 mm
// along x (inside the condition's range), no paper surface, the source `manual` with the amounts that were entered, and the hash of the
// condition file it was made under.
m2e::ConfirmedPosition HandPositionOf(const m2e::LoadedFixedCompositeConditionV3& loaded) {
    m2e::ConfirmedPosition position;
    position.mapping = m2e::RegisteredMapping{loaded.condition.base_pose, m2e::SurfacePlane{}, std::nullopt};
    position.mapping.pose.tx_mm += 0.5;
    position.source = m2e::ConfirmedPositionSource::manual;
    position.serial = 7;
    position.condition_sha256 = loaded.file_sha256;
    position.base_source = m2e::ConfirmedPositionSource::fixed_condition;
    position.manual_entered = m2e::HandCounts{4, 0, 0};
    return position;
}

// The condition's own position as a shot carries it when nothing was moved by hand: the base pose of the condition, no paper surface, the source
// `fixed_condition`, the serial of the grant (any number here), and the hash of the condition file it was made under.
m2e::ConfirmedPosition OwnPositionAtShotOf(const m2e::LoadedFixedCompositeConditionV3& loaded) {
    auto position = ConditionOwnConfirmedPosition(loaded);
    position.serial = 7;
    return position;
}

// What a world of the desk is made with, besides its run numbers.
//  - hand_position: C was drawn at a position set by hand when the two shots were asked for (the frozen view of each shot carries it).
//  - first_mark: the mark of the calibration in force from the start. The reader of the mark is then a stand-in that answers this state every
//    time it is asked (the desk reads it when it is made); none: the shared reader on the settings of the sandbox, which hold the revision 1
//    that a technician placed (notCalibrated). A world with a first mark writes no revision in its scenes, so the stand-in is never asked to
//    follow a writing.
//  - confirm_sink_fails: the sink of the confirmation cannot be made (it answers nothing), so a decision to use writes nothing.
//  - read_back_fails: the sink of the confirmation places the revision and then cannot read it back (its second reading of the revision in
//    force answers nothing), which the confirmation reports as a stop (readback-failed) with the new revision already in force.
//  - own_position: C was drawn at the condition's own position when the two shots were asked for (what the Agent's shot carries when no hand
//    position is set: CaptureSetupFromFrozenView gives a registered capture the position of the grant, never none). With neither this nor
//    hand_position no position is drawn, which only the development window reaches (a pair shot while no picture of C is drawn).
struct DriveOptions {
    bool hand_position = false;
    std::optional<RecalibrationMarkState> first_mark;
    bool confirm_sink_fails = false;
    bool read_back_fails = false;
    bool own_position = false;
    // The folder that the job reads the settings from is the folder that holds the run folders, so that the job's record folder is among the settings
    // (the finding staging-in-settings). Only TestDeskJobNotStarted sets it; the job refuses before it reads anything.
    bool settings_read_holds_runs = false;
};

// The sink of the confirmation of the agent with one fault: its second reading of the revision in force (the read-back, step 5 of
// RunRecalibrationConfirmCore) answers nothing. Everything else is the real sink's.
class ReadBackFailsSink final : public RecalibrationConfirmSink {
public:
    explicit ReadBackFailsSink(std::unique_ptr<RecalibrationConfirmSink> inner) : inner_(std::move(inner)) {}
    std::optional<m2e::LoadedFixedCompositeConditionV3> ReadActiveRevision() override {
        if (++reads_ >= 2) return std::nullopt;
        return inner_->ReadActiveRevision();
    }
    void PublishMark(std::string_view name, const std::vector<std::uint8_t>& bytes) override { inner_->PublishMark(name, bytes); }
    std::string PublishProfile(const std::string& profile_bytes) override { return inner_->PublishProfile(profile_bytes); }
    void PublishRevision(const m2e::FixedCompositeConditionV3& condition) override { inner_->PublishRevision(condition); }
    bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes) override { return inner_->WriteConfirmationRecord(bytes); }

private:
    std::unique_ptr<RecalibrationConfirmSink> inner_;
    int reads_ = 0;
};

class DriveWorld {
public:
    explicit DriveWorld(unsigned first_run_number, bool hand_position = false)
        : DriveWorld(first_run_number, DriveOptions{hand_position, std::nullopt, false}) {}
    DriveWorld(unsigned first_run_number, const DriveOptions& options) {
        settings_ = MakeSettingsIn(sandbox_.Settings(), false);
        initial_ = Snapshot(settings_);
        condition_sha_ = Active(settings_)->file_sha256;
        mat_frames_ = ps::WriteFrames(sandbox_.Folder("mat-pair"), ps::Flat(60), ps::Flat(200));
        drawing_frames_ = ps::WriteFrames(sandbox_.Folder("drawing-pair"), ps::Flat(128), ps::Flat(131));
        mat_run_ = MakeRun(sandbox_, first_run_number);
        drawing_run_ = MakeRun(sandbox_, first_run_number + 1);
        setup_.selection = m2e::SelectFixedComposite(settings_ / m2e::kFixedCompositeConditionName, ps::Hash());
        setup_.geometry = m2e::PreviewReviewGeometry{460, 307, 229, 3, 11, m2e::MountOrientation::normal};
        if (options.hand_position) {
            const auto* loaded = setup_.selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*setup_.selection.loaded) : nullptr;
            if (!loaded) throw std::runtime_error("the settings hold a condition v3");
            setup_.position = HandPositionOf(*loaded);
        } else if (options.own_position) {
            const auto* loaded = setup_.selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*setup_.selection.loaded) : nullptr;
            if (!loaded) throw std::runtime_error("the settings hold a condition v3");
            setup_.position = OwnPositionAtShotOf(*loaded);
        }
        facts.flow = GoodHostFacts();
        facts.flow.condition_sha256 = condition_sha_;
        facts.flow.registration_sha256 = std::string(64, '7');
        facts.sessions_closed = true;
        facts.sequence_in_force = 1;

        WpdAgentRecalibrationBoundaries b;
        b.job_sink = [this](const rs::RecordRun& run) -> std::unique_ptr<RecalibrationRecordSink> {
            return std::make_unique<WpdAgentRecalibrationRecordSink>(run, [this](std::string_view line) { AddLog(line); });
        };
        if (options.confirm_sink_fails) {
            b.confirm_sink = [this](const rs::RecordRun&, const std::string&) -> std::unique_ptr<RecalibrationConfirmSink> {
                ++confirm_sinks_asked_;
                return nullptr;
            };
        } else {
            b.confirm_sink = [this, read_back_fails = options.read_back_fails](const rs::RecordRun& run, const std::string& profile) -> std::unique_ptr<RecalibrationConfirmSink> {
                ++confirm_sinks_asked_;
                const auto records = rs::TrustedRecordRoot::ForKnownFolder();
                std::unique_ptr<RecalibrationConfirmSink> sink = std::make_unique<WpdAgentRecalibrationConfirmSink>(
                    rs::TrustedSettingsRoot::ForSameKnownFolder(records), run, *rs::ProfileSha256::Check(profile), ps::Hash());
                if (read_back_fails) return std::make_unique<ReadBackFailsSink>(std::move(sink));
                return sink;
            };
        }
        if (options.first_mark) b.read_mark = [mark = *options.first_mark] { return mark; };
        else b.read_mark = [this] { return ReadRecalibrationMarkFromFolders(settings_, sandbox_.Root() / "earlier-records", ps::Hash()); };
        b.read_condition = [this] { return ReadConditionV3InForce(settings_, ps::Hash()); };
        b.compose_pair = a0::phase0::experimental::RecalibrationTestCompose();
        b.settings_read_folder = options.settings_read_holds_runs ? drawing_run_->Path().parent_path() : settings_;
        b.hash = ps::Hash();
        b.computation = FakeComputation(Fake::ready);
        const auto inner = b.computation.propose_from_mat;
        b.computation.propose_from_mat = [this, inner](const rc::Inputs& in, const std::array<rc::MatGridReading, 2>& readings,
                                                       const std::array<std::string, 2>& shas, std::int64_t bottom) {
            while (hold_job_.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return inner(in, readings, shas, bottom);
        };
        b.lifetime_permits = [] { return true; };
        b.utc_now = [] { return std::string(kMeasuredAt); };
        b.seed = [n = std::uint64_t{41}]() mutable { return n += 2; };
        b.thread_count = 2;
        b.log = [this](std::string_view line) { AddLog(line); };
        desk = std::make_unique<WpdAgentRecalibrationDesk>(std::move(b));
        // What the boundary over the desk does when the session first gives a condition (WpdAgentRecalibrationOver::Facts): the mark is read for it.
        desk->RefreshMark(facts.flow.condition_sha256);
    }
    ~DriveWorld() {
        hold_job_ = false;
        desk.reset();
    }

    [[nodiscard]] WpdAgentCalibrationShot Shot(WpdAgentCapturePurpose purpose) const {
        const bool mat = purpose == WpdAgentCapturePurpose::calibration_mat;
        const auto& frames = mat ? mat_frames_ : drawing_frames_;
        auto shot = FakeShot(purpose, facts);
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
        if (desk->Adopt(step, facts)) ++ticks.resume_live;
        return true;
    }
    bool PressOpen() { return Press(RecalibrationFlowEvent::Open()); }
    bool PressShoot(RecalibrationShot shot) { return Press(RecalibrationFlowEvent::Shoot(shot, Serial())); }
    bool PressDecide(RecalibrationDecision decision) { return Press(RecalibrationFlowEvent::Decide(decision, Serial(), OutcomeId())); }
    void EndShot(WpdAgentCapturePurpose purpose) {
        if (desk->ShotEnded(Shot(purpose), facts)) ++ticks.resume_live;
    }
    // Runs the desk's ticks until `done`; false when the time ran out.
    template<class Done>
    bool Pump(Done done, std::chrono::seconds limit) {
        const auto end = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) return false;
            auto tick = desk->Advance(facts);
            if (tick.resume_live) ++ticks.resume_live;
            if (tick.composed) ticks.composed = std::move(tick.composed);
            if (tick.condition_written) ticks.condition_written = true;
            if (tick.condition_may_be_written) ticks.condition_may_be_written = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return true;
    }
    // The way to the result: the first shot, the second shot, the job.
    bool ToResult() {
        if (!PressOpen() || !PressShoot(RecalibrationShot::mat)) return false;
        EndShot(WpdAgentCapturePurpose::calibration_mat);
        if (!PressShoot(RecalibrationShot::drawing)) return false;
        EndShot(WpdAgentCapturePurpose::calibration_drawing);
        return Pump([this] { return desk->Phase() == RecalibrationPhase::result; }, std::chrono::seconds(600));
    }
    void HoldJob(bool hold) { hold_job_ = hold; }

    std::vector<std::string> LogCopy() {
        std::lock_guard<std::mutex> lock(log_mutex_);
        return log_;
    }
    [[nodiscard]] const fs::path& Settings() const { return settings_; }
    [[nodiscard]] const std::map<std::string, std::string>& Initial() const { return initial_; }
    [[nodiscard]] const rs::RecordRun& DrawingRun() const { return *drawing_run_; }
    [[nodiscard]] const rs::RecordRun& MatRun() const { return *mat_run_; }
    [[nodiscard]] const ps::Frames& DrawingFrames() const { return drawing_frames_; }
    // What the shots were asked for with: the geometry of the shot and the position that C was drawn with (none when no position is drawn).
    [[nodiscard]] const m2e::PreviewReviewGeometry& ShotGeometry() const { return setup_.geometry; }
    [[nodiscard]] const std::optional<m2e::ConfirmedPosition>& PositionAtShot() const { return setup_.position; }
    [[nodiscard]] const std::string& ConditionSha() const { return condition_sha_; }
    // The condition (its file's SHA-256) that the shots were asked for under: the selection that their setup holds, the way the camera program's
    // shot.condition_sha256 is taken. The window takes it from the condition that its live view had loaded when the shot was asked for. It does not
    // depend on whether a position was drawn; it is empty only when no condition v3 is in force.
    [[nodiscard]] std::string ConditionAtShot() const {
        const auto* loaded = setup_.selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*setup_.selection.loaded) : nullptr;
        return loaded ? loaded->file_sha256 : std::string{};
    }
    [[nodiscard]] const Sandbox& Box() const { return sandbox_; }
    // How many times the desk asked for the sink of the confirmation.
    [[nodiscard]] unsigned ConfirmSinksAsked() const { return confirm_sinks_asked_.load(); }

    WpdAgentRecalibrationFacts facts;
    std::unique_ptr<WpdAgentRecalibrationDesk> desk;
    Ticks ticks;

private:
    void AddLog(std::string_view line) {
        std::lock_guard<std::mutex> lock(log_mutex_);
        log_.emplace_back(line);
    }
    Sandbox sandbox_;
    fs::path settings_;
    std::map<std::string, std::string> initial_;
    std::string condition_sha_;
    ps::Frames mat_frames_, drawing_frames_;
    std::optional<rs::RecordRun> mat_run_, drawing_run_;
    WpdAgentStillCaptureSetup setup_;
    std::atomic<bool> hold_job_{false};
    std::atomic<unsigned> confirm_sinks_asked_{0};
    std::mutex log_mutex_;
    std::vector<std::string> log_;
};

// ---- The development window's decided pair (a copy of what the window does; settings_root_source_tests.cmake holds the copy to the window's text) ----
// What the window keeps of the pair of the drawing for the composite that a decision makes of it (RecalibrationCaptureRecord, wpd_recalibration_ui.hpp):
// the two originals with their SHA-256, the id of the pair, and what the shot was asked for with: the geometry that every pair capture is given and
// the position that C was drawn with at that moment (none when no position is drawn).
struct WindowRecord {
    std::array<fs::path, 2> originals;
    std::array<std::string, 2> sha;
    std::string pair_id;
    std::optional<m2e::PreviewReviewGeometry> geometry;
    std::optional<m2e::ConfirmedPosition> position;
    // The condition that C was drawn with when the shot was asked for: the selection of the shot (the window keeps it beside the position, but it
    // is not taken from it: a pair shot with no position drawn has it too).
    std::string condition_sha256;
};

// The position that the window gives its decided pair: the one rule of DecidedPairPosition, which the Agent's desk uses too. The position of the shot,
// as long as the condition in force is the one the shot was taken under; a condition that was replaced meanwhile (a calibration that was used) drops
// it, a position set by hand with it, for the new condition's own position; "quit", a result that cannot be used and a confirmation that wrote
// nothing leave the condition as it was, so the position is given as it was.
std::optional<m2e::ConfirmedPosition> RecalibrationDecidedPosition(const WindowRecord& record, const m2e::FixedCompositeSelection& selection) {
    const auto* condition = selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) : nullptr;
    return DecidedPairPosition(record.condition_sha256, record.position, condition);
}

struct DecidedMade {
    std::string jpeg_sha256;
    std::optional<m2e::SavedStillReview> saved;
    // The line that the window adds when its pair was made with a revision other than the one it expected (RecalibrationDecidedRevisionRow).
    std::optional<std::string> revision_line;
};

// The composite of the window's assembly of the drawing's pair, with the condition that the settings folder holds now (ComposeDecidedRecalibrationPair):
// the window's one composing call (ComposeWindowPair) with the geometry of the shot, the position above, its declaration that its live view takes a
// corrected position, and its merge policy. A condition v3 does not read the merge policy (the source check holds that, in the branch of
// ComposePairWithSelection), so none is given here.
// `written_revision_sha256`: the revision that the decision wrote (empty when it wrote none), as the window hands it to its composing.
DecidedMade WindowDecidedComposite(DriveWorld& world, const std::string& name, const std::string& written_revision_sha256 = {}) {
    WindowRecord record;
    record.originals = {world.DrawingFrames().a, world.DrawingFrames().b};
    record.sha = {ps::Sha(world.DrawingFrames().a), ps::Sha(world.DrawingFrames().b)};
    record.pair_id = "window-" + name;
    record.geometry = world.ShotGeometry();
    record.position = world.PositionAtShot();
    // The condition of the shot is the selection that the shots were asked for under, with a position or without one.
    record.condition_sha256 = world.ConditionAtShot();
    const auto review_directory = world.Box().Folder("window-composite-" + name) / "review";
    fs::create_directories(review_directory);
    const auto selection = m2e::SelectFixedComposite(world.Settings() / m2e::kFixedCompositeConditionName, ps::Hash());
    const bool survives_deadline = selection.loaded && std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) != nullptr;
    m2e::StillReviewRequest request;
    request.camera_a_original = record.originals[0];
    request.camera_b_original = record.originals[1];
    request.camera_a_sha256 = record.sha[0];
    request.camera_b_sha256 = record.sha[1];
    request.output_directory = review_directory;
    request.pair_id = record.pair_id;
    request.geometry = *record.geometry;
    request.deadline = std::chrono::steady_clock::now() + kRecalibrationSampleWindow;
    const auto composed = ComposePairWithSelection(selection, request, std::nullopt, RecalibrationDecidedPosition(record, selection), survives_deadline, true);
    Check(composed.review.has_value(), "the window's assembly made the composite of the drawing's pair: " + name + " " + composed.detail);
    DecidedMade made;
    if (!composed.review) return made;
    made.jpeg_sha256 = composed.review->sha256;
    made.saved = m2e::LoadSavedStillReview(composed.review->report);
    if (const auto* in_force = survives_deadline ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) : nullptr) {
        const std::string& expected_revision = written_revision_sha256.empty() ? record.condition_sha256 : written_revision_sha256;
        made.revision_line = RecalibrationDecidedRevisionRow(expected_revision, in_force->file_sha256, in_force->condition.revision.sequence);
    }
    return made;
}

std::optional<m2e::SavedStillReview> AgentCompositeReview(DriveWorld& world) {
    const auto report = world.DrawingRun().Path() / "review" / "uncalibrated-review.json";
    if (!Exists(report)) return std::nullopt;
    return m2e::LoadSavedStillReview(report);
}

// What a composite's report says of the position it was given: the position as recorded, and whether the report names a position at all (a
// position that was used, or one that the writer refused).
std::optional<m2e::ConfirmedPosition> RecordedPosition(const m2e::SavedStillReview& saved) {
    if (!saved.fixed_composite_registration) return std::nullopt;
    return saved.fixed_composite_registration->registration.confirmed_position;
}
bool NamesAPosition(const m2e::SavedStillReview& saved) {
    if (!saved.fixed_composite_registration) return false;
    const auto& registration = saved.fixed_composite_registration->registration;
    return registration.confirmed_position.has_value() || registration.refused_position.has_value();
}
bool SameRecordedPosition(const std::optional<m2e::ConfirmedPosition>& a, const std::optional<m2e::ConfirmedPosition>& b) {
    if (a.has_value() != b.has_value()) return false;
    if (!a) return true;
    const auto& x = a->mapping.pose;
    const auto& y = b->mapping.pose;
    return x.rx_deg == y.rx_deg && x.ry_deg == y.ry_deg && x.rz_deg == y.rz_deg && x.tx_mm == y.tx_mm && x.ty_mm == y.ty_mm && x.tz_percent == y.tz_percent &&
        a->mapping.surface.h0_mm == b->mapping.surface.h0_mm && a->mapping.surface.slope_x == b->mapping.surface.slope_x &&
        a->mapping.surface.slope_y == b->mapping.surface.slope_y && a->source == b->source && a->serial == b->serial &&
        a->condition_sha256 == b->condition_sha256 && a->base_source == b->base_source && a->manual_entered == b->manual_entered;
}

// A position that is the condition's own: from the condition (fixed-condition), with no hand amounts, the base pose, no paper surface.
bool IsOwnPositionOf(const std::optional<m2e::ConfirmedPosition>& position, const m2e::LoadedFixedCompositeConditionV3& loaded) {
    return position.has_value() && position->source == m2e::ConfirmedPositionSource::fixed_condition && position->condition_sha256 == loaded.file_sha256 &&
        !position->manual_entered.has_value() && !position->base_source.has_value() && m2e::IsConditionPosition(*position, loaded.condition.base_pose);
}

// The composite after a decision, as the agent made it (the desk's own composing) and as the window's assembly makes it of the same pair: the same
// JPEG, and the same position in the report. `position_expected`: both composites are given a position (the position of the shot, for a calibration
// that was not used and a shot taken at a hand position; or the new condition's own position when the condition was replaced); otherwise neither
// report names a position (none was drawn). `own_position`: that position is the condition in force's own, the base pose with no paper surface.
void CheckDecidedAgainstWindow(DriveWorld& world, const std::string& name, bool position_expected, std::string* agent_sha_out = nullptr,
    bool own_position = false) {
    const auto agent = AgentCompositeReview(world);
    // The revision that the decision wrote is the one in force when the desk says it wrote one (the window hands it to its composing the same way).
    const auto in_force_now = Active(world.Settings());
    const std::string written_revision = world.ticks.condition_written && in_force_now ? in_force_now->file_sha256 : std::string{};
    const auto window = WindowDecidedComposite(world, name, written_revision);
    Check(agent.has_value() && window.saved.has_value(), name + ": both the agent and the window made a composite of the drawing's pair, with a report");
    if (agent_sha_out) *agent_sha_out = agent ? agent->jpeg_sha256 : std::string{};
    if (!agent || !window.saved) return;
    // The revision the two composites were made with is the same one (the report names the condition's file and its number), and when it is not the
    // one that the flow went by, both say so in the same line.
    Check(agent->fixed_composite_registration.has_value() == window.saved->fixed_composite_registration.has_value(), name + ": both reports name the registration, or neither");
    if (agent->fixed_composite_registration && window.saved->fixed_composite_registration)
        Check(agent->fixed_composite_registration->condition_sha256 == window.saved->fixed_composite_registration->condition_sha256 &&
                agent->fixed_composite_registration->condition_sequence == window.saved->fixed_composite_registration->condition_sequence,
            name + ": both reports name the same condition revision");
    std::optional<std::string> agent_line;
    if (world.ticks.composed)
        for (const auto& row : world.ticks.composed->first.rows)
            if (row.kind == "calibrationRevision") agent_line = row.text;
    Check(agent_line == window.revision_line, name + ": the line that names the revision is the same in the agent's result and in the window's words");
    Check(!agent->jpeg_sha256.empty() && agent->jpeg_sha256 == window.jpeg_sha256,
        name + ": the JPEG of the composite after the decision is the JPEG of the window's assembly of the same pair (" + agent->jpeg_sha256.substr(0, 8) + " / " +
            window.jpeg_sha256.substr(0, 8) + ")");
    Check(SameRecordedPosition(RecordedPosition(*agent), RecordedPosition(*window.saved)), name + ": both reports record the same position (or none)");
    Check(NamesAPosition(*agent) == position_expected && NamesAPosition(*window.saved) == position_expected,
        name + (position_expected ? ": a position reached both composites" : ": no position reached either composite"));
    if (own_position) {
        Check(in_force_now.has_value() && IsOwnPositionOf(RecordedPosition(*agent), *in_force_now) && IsOwnPositionOf(RecordedPosition(*window.saved), *in_force_now),
            name + ": the position that both composites were given is the condition in force's own (the hand position of the shot was dropped with its condition)");
    }
}

// Presses that have to be refused in the stage that the desk is in: an old serial, another outcome id, a press that does not fit the stage.
// Nothing changes: not the stage, not the settings folder, not the records.
void CheckNoPressWritesAnything(DriveWorld& world, const std::string& label, bool records_stand_still = true) {
    const auto phase = world.desk->Phase();
    const auto settings_before = Snapshot(world.Settings());
    const auto records_before = Snapshot(world.Box().Base() / "operator-wpd");
    const auto serial = world.Serial();
    const auto outcome = world.OutcomeId();
    std::vector<std::pair<std::string, RecalibrationFlowEvent>> presses{
        {"shoot the mat on an old serial", RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, serial + 1)},
        {"shoot the drawing on an old serial", RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, serial + 1)},
        {"abort on an old serial", RecalibrationFlowEvent::Abort(serial + 1)},
        {"use on an old serial", RecalibrationFlowEvent::Decide(RecalibrationDecision::use, serial + 1, outcome)},
        {"use unchecked on an old serial", RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, serial + 1, outcome)},
        {"retake on an old serial", RecalibrationFlowEvent::Decide(RecalibrationDecision::retake, serial + 1, outcome)},
        {"leave on an old serial", RecalibrationFlowEvent::Leave(serial + 1)},
        {"use unchecked on another outcome", RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, serial, outcome + 1)},
        {"quit on another outcome", RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, serial, outcome + 1)},
    };
    if (phase != RecalibrationPhase::guide) presses.emplace_back("shoot the mat out of the guide", RecalibrationFlowEvent::Shoot(RecalibrationShot::mat, serial));
    if (phase != RecalibrationPhase::awaiting_drawing) presses.emplace_back("shoot the drawing out of the wait", RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, serial));
    if (phase != RecalibrationPhase::computing) presses.emplace_back("abort out of the computation", RecalibrationFlowEvent::Abort(serial));
    if (phase != RecalibrationPhase::guide && phase != RecalibrationPhase::awaiting_drawing)
        presses.emplace_back("leave out of the guide and the wait", RecalibrationFlowEvent::Leave(serial));
    if (phase != RecalibrationPhase::idle) presses.emplace_back("open a second time", RecalibrationFlowEvent::Open());
    if (phase != RecalibrationPhase::result) {
        presses.emplace_back("use out of the result", RecalibrationFlowEvent::Decide(RecalibrationDecision::use, serial, outcome));
        presses.emplace_back("use unchecked out of the result", RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, serial, outcome));
        presses.emplace_back("quit out of the result", RecalibrationFlowEvent::Decide(RecalibrationDecision::quit, serial, outcome));
    } else {
        presses.emplace_back("use for an unchecked result", RecalibrationFlowEvent::Decide(RecalibrationDecision::use, serial, outcome));
    }
    for (const auto& [name, event] : presses) {
        const auto step = world.desk->Judge(event, world.facts);
        Check(!step.accepted, label + ": refused: " + name);
    }
    Check(world.desk->Phase() == phase && world.Serial() == serial, label + ": the stage and its serial are as they were after the refused presses");
    Check(Snapshot(world.Settings()) == settings_before, label + ": the settings folder is as it was after the refused presses");
    if (records_stand_still) Check(Snapshot(world.Box().Base() / "operator-wpd") == records_before, label + ": the records are as they were after the refused presses");
}

// Everything that the agent's words say, in every stage, holds none of the needles: the folder of the test, the registration's digest, the
// condition's SHA-256, and the names of the cameras (a stand-in of the live S and of the identifiers that must not leave the agent).
void CheckNoNeedles(DriveWorld& world, const std::string& label) {
    const auto state = world.desk->StateOf(world.facts);
    std::vector<std::string> texts;
    for (const auto& row : state.entry_rows) texts.push_back(row.text);
    for (const auto& row : state.rows) texts.push_back(row.text);
    for (const auto& row : state.in_force.rows) texts.push_back(row.text);
    texts.push_back(state.in_force.chip);
    for (const auto& choice : state.choices) {
        texts.push_back(choice.label);
        texts.push_back(choice.reason);
    }
    for (const auto& line : world.LogCopy()) texts.push_back(line);
    const std::vector<std::string> needles{world.Box().Root().string(), world.Box().Root().generic_string(), world.facts.flow.registration_sha256,
        world.ConditionSha(), "CAM-A", "CAM-B", "original.jpg"};
    for (const auto& text : texts)
        for (const auto& needle : needles)
            Check(text.find(needle) == std::string::npos, label + ": a sentence or a log line holds no " + (needle.size() > 20 ? needle.substr(0, 8) + "..." : needle));
}

// The rows of a composite that the desk made after a decision, or of a drawing pair that only a deadline stopped (R0 5.2): it says once that
// it is unconfirmed, it has one `calibration` row in the sentence given, a `calibrationMark` row exactly when the mark at the composing was
// unchecked, lineNotMet or unknown, and the four kinds that the limit of the rows never drops come first, in the order result, unconfirmed,
// calibrationMark, calibration.
void CheckDeskCompositeRows(const WpdAgentV3Result& result, const std::string& calibration_sentence, bool mark_expected, const std::string& label) {
    std::size_t unconfirmed = 0;
    std::size_t calibration = 0;
    std::size_t mark = 0;
    bool calibration_words = true;
    bool in_order = true;
    int last_rank = -1;
    for (const auto& row : result.rows) {
        if (row.kind == "unconfirmed") ++unconfirmed;
        if (row.kind == "calibrationMark") ++mark;
        if (row.kind == "calibration") {
            ++calibration;
            calibration_words = calibration_words && row.text == calibration_sentence;
        }
        const int rank = wpd_agent_recalibration_desk_detail::ResultRowRank(row.kind);
        in_order = in_order && rank >= last_rank;
        last_rank = rank;
    }
    Check(!result.rows.empty() && result.rows.front().kind == "result", label + ": the result's own sentence is the first row");
    Check(unconfirmed == 1, label + ": the composite says once that it is unconfirmed");
    Check(calibration == 1 && calibration_words, label + ": one calibration row, in the sentence of the calibration's end");
    Check(mark == (mark_expected ? 1U : 0U), label + (mark_expected ? ": the row of an unchecked calibration is there, once" : ": no row of an unchecked calibration"));
    Check(in_order, label + ": the kept rows come first, in the order result, unconfirmed, calibrationMark, calibration");
}

// #464 H-4: the warning on the result of a calibration whose revision is the first one of the new record format (v4). The decision is made on
// the text that the confirmation writes and on the chain of revisions, with the reader that tells a v4 record (ParseFixedCompositeConditionV3:
// `placement` is set exactly for a v4, and the writer writes a v4 exactly for a condition with a placement). The desk reaches a candidate with
// a placement only through a job at another placement, which this program does not drive (the job's own scene is in
// recalibration_rig_layout_tests); so the decision is held here on the function the desk calls, and the desk is held on today's placement,
// which must show no row (TestDeskUse).
void TestFirstNewFormatRevisionNotice(const RecalibrationJobOutcome& base) {
    namespace detail = wpd_agent_recalibration_desk_detail;
    Check(base.candidate.has_value(), "first v4 notice: the outcome of the scene has a candidate");
    if (!base.candidate) return;
    const std::string today_text = base.candidate->text;
    Check(!m2e::ParseFixedCompositeConditionV3(today_text).placement, "first v4 notice: the candidate of today's placement is a v3 record");

    // A v4 record: the candidate's condition at a placement that v3 cannot say (B on the left, no turn).
    const m2e::RigPlacement placement{m2e::PlacedCamera{m2e::RigBody::cam_b, m2e::QuarterTurns::Check(0)},
        m2e::PlacedCamera{m2e::RigBody::cam_a, m2e::QuarterTurns::Check(0)}};
    Check(!m2e::IsMountOrientationPlacement(placement), "first v4 notice: B on the left is a placement that v3 cannot say");
    auto condition = base.candidate->condition;
    condition.placement = placement;
    condition.orientation = m2e::UniformMountOrientation(placement).value_or(m2e::MountOrientation::normal);
    std::string v4_text;
    try {
        v4_text = m2e::FormatFixedCompositeConditionV3(condition) + "\n";
    } catch (const std::exception& error) {
        Check(false, std::string("first v4 notice: the v4 record is made (") + error.what() + ")");
        return;
    }
    Check(m2e::ParseFixedCompositeConditionV3(v4_text).placement == std::optional<m2e::RigPlacement>(placement),
        "first v4 notice: the reader tells the v4 record by its placement");

    Sandbox box;
    const auto settings = MakeSettingsIn(box.Settings(), false);
    const auto revisions = settings / std::string(m2e::kFixedCompositeRevisionFolderName);
    const auto write = [](const fs::path& path, const std::string& text) {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << text;
    };
    const auto hash = ps::Hash();

    // The chain alone: no revision at all is not a chain to compare with; links of the old format only hold no new one; one new one holds it.
    {
        RecalibrationRevisionLink old_link, new_link;
        new_link.new_format = true;
        Check(!detail::ChainHasNoNewFormatRevision({}), "first v4 notice: an empty chain says no row");
        Check(detail::ChainHasNoNewFormatRevision({old_link, old_link}), "first v4 notice: a chain of the old format only holds no new one");
        Check(!detail::ChainHasNoNewFormatRevision({old_link, new_link}) && !detail::ChainHasNoNewFormatRevision({new_link, old_link}) &&
                !detail::ChainHasNoNewFormatRevision({old_link, new_link, old_link}),
            "first v4 notice: a chain with a new one in it, at any place, holds it");
    }

    // Today's placement: the record is v3, so there is no row, whatever the chain holds.
    Check(!detail::WritesFirstNewFormatRevision(today_text, settings, hash), "first v4 notice: a v3 record is not the first of the new format");
    // A v4 record and a chain of v3 records only (the reader of the chain reads the files): the first of the new format.
    {
        RecalibrationFolderMarkSource source(settings, fs::path{}, hash);
        const auto chain = source.ReadRevisionChain();
        Check(chain.size() == 1 && !chain.front().new_format, "first v4 notice: the chain of the scene is one revision of the old format");
    }
    Check(detail::WritesFirstNewFormatRevision(v4_text, settings, hash), "first v4 notice: a v4 record on a chain without a v4 is the first");
    // A partial file is not a revision of the chain (the reader of the chain does not count it).
    write(revisions / (m2e::FixedCompositeRevisionFileName(2) + ".partial"), v4_text);
    Check(detail::WritesFirstNewFormatRevision(v4_text, settings, hash), "first v4 notice: a partial file is not a v4 revision of the chain");

    // A v4 revision that is not the newest: v1 old format, v2 new format, v3 old format. Whether the reader of the chain takes this chain (it
    // checks the parents and the profile of the newest only, as far as this scene knows: not run) is looked at, and the answer is no row either way.
    {
        const auto first_sha = Active(settings)->file_sha256;
        auto second = condition;
        second.revision.sequence = 2;
        second.revision.parent_sha256 = first_sha;
        const auto second_text = m2e::FormatFixedCompositeConditionV3(second) + "\n";
        write(revisions / m2e::FixedCompositeRevisionFileName(2), second_text);
        auto third = base.candidate->condition;
        third.revision.sequence = 3;
        third.revision.parent_sha256 = hash(std::vector<unsigned char>(second_text.begin(), second_text.end()));
        write(revisions / m2e::FixedCompositeRevisionFileName(3), m2e::FormatFixedCompositeConditionV3(third) + "\n");
        std::vector<RecalibrationRevisionLink> chain;
        try {
            RecalibrationFolderMarkSource source(settings, fs::path{}, hash);
            chain = source.ReadRevisionChain();
        } catch (const std::exception&) {
            chain.clear();
        }
        if (chain.size() == 3)
            Check(!chain[0].new_format && chain[1].new_format && !chain[2].new_format, "first v4 notice: the reader of the chain says which revision is of the new format");
        Check(!detail::WritesFirstNewFormatRevision(v4_text, settings, hash),
            "first v4 notice: a chain that holds a v4 revision, newest or not, has its first already (or cannot be read: no row)");
        Check(!detail::WritesFirstNewFormatRevision(today_text, settings, hash), "first v4 notice: a v3 record is still not the first of the new format");
    }

    // What cannot be read or told says no row (a warning that is missing stops nothing).
    Check(!detail::WritesFirstNewFormatRevision(v4_text, box.Root() / "no-such-settings", hash), "first v4 notice: a settings folder that is not there says no row");
    Check(!detail::WritesFirstNewFormatRevision(v4_text, fs::path{}, hash), "first v4 notice: an empty settings folder says no row");
    Check(!detail::WritesFirstNewFormatRevision(v4_text, fs::path("relative-settings"), hash), "first v4 notice: a settings folder that is not absolute says no row");
    Check(!detail::WritesFirstNewFormatRevision(v4_text, settings, m2e::FixedCompositeSha256{}), "first v4 notice: no SHA-256 provider says no row");
    Check(!detail::WritesFirstNewFormatRevision(std::string{}, settings, hash) && !detail::WritesFirstNewFormatRevision("not a record", settings, hash),
        "first v4 notice: a text that is not a record says no row");

    // The sentence: the draft of rig_layout_text.hpp and a full stop, a row of the warning kind that no other row repeats.
    const auto text = RecalibrationFirstNewFormatRevisionWarningText();
    Check(text == std::string(a0::phase0::experimental::rig_layout_text::kFirstNewFormatRevisionDraft) + "。" && text.find("CAM") == std::string::npos,
        "first v4 notice: the sentence is the draft and a full stop, and names no camera");
    bool found = false;
    for (const auto& row : RecalibrationFixedRows())
        if (row.text == text) found = row.kind == RecalibrationRowKind::warning;
    Check(found, "first v4 notice: it is one of the fixed rows, as a warning");
}

void TestDeskUse(std::vector<std::string>& summary) {
    DriveWorld world(400);
    Check(world.desk->Phase() == RecalibrationPhase::idle, "use: the desk starts idle");
    CheckNoPressWritesAnything(world, "use, idle");
    Check(world.PressOpen() && world.desk->Phase() == RecalibrationPhase::guide, "use: the guide is opened");
    CheckNoPressWritesAnything(world, "use, guide");
    Check(world.PressShoot(RecalibrationShot::mat) && world.desk->Phase() == RecalibrationPhase::capturing_mat, "use: the first shot is asked for");
    world.EndShot(WpdAgentCapturePurpose::calibration_mat);
    Check(world.ticks.resume_live == 1 && world.desk->Phase() == RecalibrationPhase::awaiting_drawing, "use: Live is asked for once after the first shot");
    CheckNoPressWritesAnything(world, "use, awaiting the drawing");
    Check(world.PressShoot(RecalibrationShot::drawing), "use: the second shot is asked for");
    world.HoldJob(true);
    world.EndShot(WpdAgentCapturePurpose::calibration_drawing);
    Check(world.desk->Phase() == RecalibrationPhase::computing && world.ticks.resume_live == 1, "use: the job runs and Live is not asked for after the second shot");
    CheckNoPressWritesAnything(world, "use, computing", false);
    world.HoldJob(false);
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::result; }, std::chrono::seconds(600)), "use: the job ends in a result");
    Check(world.ticks.resume_live == 1, "use: Live is not asked for when the job ends");
    CheckNoPressWritesAnything(world, "use, result");
    Check(world.ticks.composed == std::nullopt, "use: nothing was composed before the decision");
    Check(Snapshot(world.Settings()) == world.Initial(), "use: nothing is written to the settings folder before the person decides");

    // What the result says: the choices of an unchecked result, the two pictures with the size and SHA-256 of the files in the run.
    const auto state = world.desk->StateOf(world.facts);
    Check(state.outcome.has_value() && state.outcome->verdict == WpdAgentV3Verdict::UsableUnverified && state.outcome->unverified_kind == WpdAgentV3UnverifiedKind::Unchecked,
        "use: the stand-in result is an unchecked calibration");
    std::vector<WpdAgentV3RecalibrationAction> actions;
    for (const auto& choice : state.choices) actions.push_back(choice.action);
    Check(actions == std::vector<WpdAgentV3RecalibrationAction>({WpdAgentV3RecalibrationAction::UseUnchecked, WpdAgentV3RecalibrationAction::Retake, WpdAgentV3RecalibrationAction::Quit}),
        "use: an unchecked result offers use unchecked, retake and quit (and not use)");
    if (state.outcome) {
        Check(state.outcome->run_id == world.DrawingRun().Path().filename().string(), "use: the result names the run of the drawing's pair");
        Check(state.outcome->images.size() == 2, "use: two pictures are named");
        const auto review = world.DrawingRun().Path() / "recalibration" / "review" / "uncalibrated-review.jpg";
        const auto crops = world.DrawingRun().Path() / "recalibration" / "seam-crops.png";
        for (const auto& image : state.outcome->images) {
            const auto& path = image.part == WpdAgentV3ImagePart::Sample ? review : crops;
            Check(Exists(path) && image.bytes == fs::file_size(path) && image.sha256 == ps::Sha(path), "use: the picture " + std::string(WpdAgentV3ImagePartName(image.part)) + " is the file in the run, by size and SHA-256");
        }
    }
    CheckNoNeedles(world, "use, result");
    // #464 H-4: today's placement writes a v3 revision, so the result has no row of a first revision of the new format; the rows that were
    // there (the warning that nothing can be undone among them) and the choices above are the same.
    {
        const auto has_row = [&](const std::string& text) {
            return std::ranges::any_of(state.rows, [&](const WpdAgentV3Row& row) { return row.text == text; });
        };
        Check(!has_row(RecalibrationFirstNewFormatRevisionWarningText()), "use: today's placement shows no row of a first revision of the new format");
        Check(has_row(RecalibrationNoUndoText()) && has_row(RecalibrationUncheckedChoiceWarningText()),
            "use: the rows of the result that were there are still there");
    }

    // The decision: only the one that the result offers writes, and it writes once.
    Check(!world.PressDecide(RecalibrationDecision::use), "use: use is not offered for an unchecked result");
    Check(Snapshot(world.Settings()) == world.Initial(), "use: the refused decision wrote nothing");
    const auto serial_at_result = world.Serial();
    const auto outcome_at_result = world.OutcomeId();
    Check(world.PressDecide(RecalibrationDecision::use_unchecked), "use: use unchecked is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "use: the flow ends after the writing and the composite");
    Check(world.ticks.resume_live == 2, "use: Live is asked for once more, after the composite (twice in all)");
    // v4 gave the decided composite's verified report to the live view; v3 does not (R0 5.2: a calibration composite never moves the live
    // view, and after a decision the position comes from the changed condition). The tick has no such report (Ticks above).
    Check(world.ticks.condition_written, "use: the desk says that a revision was written");
    Check(world.ticks.condition_may_be_written, "use: a revision that was written is one that may have been placed (#304)");
    const auto after = Snapshot(world.Settings());
    const auto added = [&] {
        std::set<std::string> names_added;
        for (const auto& [name, bytes] : Files(world.Settings()))
            if (!world.Initial().contains(name)) names_added.insert(name);
        return names_added;
    }();
    const auto profile_sha = Active(world.Settings())->condition.source.profile_file_sha256;
    const std::set<std::string> expected_added{
        std::string(m2e::kFixedCompositeRevisionFolderName) + "/" + m2e::FixedCompositeRevisionFileName(2),
        m2e::FixedCompositeProfileFileName(profile_sha),
        std::string(kRecalibrationMarkFolderName) + "/" + *RecalibrationMarkFileName(profile_sha)};
    Check(added == expected_added, "use: the settings folder gained the revision 2, the copy of the profile and the mark, and nothing else");
    {
        std::map<std::string, std::string> initial_files;
        for (const auto& [name, bytes] : world.Initial())
            if (bytes != "dir") initial_files[name] = bytes;
        Check(HasKeyWithSameBytes(Files(world.Settings()), initial_files), "use: every file that was there is there with the same bytes");
    }
    Check(ReadAll(world.Settings() / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile_sha)) ==
        FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked), "use: the mark says that the calibration was not checked");
    Check(world.desk->MarkInForce() == RecalibrationMarkState::unchecked, "use: the desk reads the mark again after the writing");
    Check(Exists(world.DrawingRun().Path() / "recalibration" / "confirmation.json"), "use: the record of the confirmation is kept beside the job's record");

    // A second decision on the same screen is refused and writes nothing.
    {
        const auto event = RecalibrationFlowEvent::Decide(RecalibrationDecision::use_unchecked, serial_at_result, outcome_at_result);
        Check(!world.desk->Judge(event, world.facts).accepted, "use: the same decision a second time is refused");
        Check(Snapshot(world.Settings()) == after, "use: and writes nothing");
    }
    // The composite after the decision: the agent's, with the condition that was just written, is the window's assembly of the same originals.
    Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided, "use: the composite is made for the purpose calibration_decided");
    if (world.ticks.composed) {
        const auto& result = world.ticks.composed->first;
        Check(result.run_id == world.DrawingRun().Path().filename().string(), "use: the result of the composite names the run of the drawing's pair");
        Check(result.kind == WpdAgentV3ResultKind::Composite, "use: the result is a composite");
        bool mark_row = false;
        for (const auto& row : result.rows)
            if (row.kind == "calibrationMark") mark_row = row.text == *RecalibrationComposedOnUncheckedRow(RecalibrationMarkState::unchecked);
        Check(mark_row, "use: a composite made on an unchecked calibration says so, in the sentence of the part");
        // The calibration row is the first line of the notice that the decision left, the one that the idle screen shows after it.
        const auto idle = world.desk->StateOf(world.facts);
        const auto confirmed = RecalibrationConfirmedLines(2, RecalibrationUnverifiedKind::unchecked);
        Check(!idle.rows.empty() && idle.rows.front().kind == RecalibrationRowKindCode(RecalibrationRowKind::notice) && !confirmed.empty() &&
            idle.rows.front().text == confirmed.front(), "use: the idle screen's first notice is the first line of the written revision");
        CheckDeskCompositeRows(result, idle.rows.empty() ? std::string{} : idle.rows.front().text, true, "use");
    }
    // ... and in the record of the drawing's run and in the log, as the window's decided pair says it (the state and its code; the window's line).
    {
        const auto record = world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json";
        Check(Exists(record) && ReadAll(record).find("\"state\":\"ComposedOnUncheckedCalibration\"") != std::string::npos &&
            ReadAll(record).find("\"errorDetail\":\"unchecked\"") != std::string::npos, "use: the record of the drawing's run says that the composite was made on an unchecked calibration");
        const auto log = world.LogCopy();
        Check(std::count(log.begin(), log.end(), std::string("recalibration_decided_composite composed_on_unchecked=1 mark_state=unchecked camera_operations=0")) == 1,
            "use: the log says it once, in the window's line");
    }
    // No position was drawn when the shots were asked for (only the window reaches that: a pair shot while no picture of C is drawn; the Agent's usual
    // shot carries the condition's own position, TestDeskDecidedAtTheConditionsOwnPosition), but the calibration was used: the condition was replaced,
    // and both composites are given the new revision's own position, the way a capture made right after the condition changed is.
    std::string agent_sha;
    CheckDecidedAgainstWindow(world, "use", true, &agent_sha, true);
    const auto state_after = world.desk->StateOf(world.facts);
    Check(state_after.phase == WpdAgentV3CalibrationPhase::Idle && state_after.in_force.mark == WpdAgentV3Mark::Unchecked &&
        state_after.in_force.chip == RecalibrationUncheckedChipText(), "use: back to idle, with the chip of an unchecked calibration");
    CheckNoNeedles(world, "use, after");
    summary.push_back("desk use composite=" + agent_sha + " revision=" + Active(world.Settings())->file_sha256);
}

void TestDeskQuit(std::vector<std::string>& summary) {
    DriveWorld world(500);
    // The settings of the sandbox hold only the revision 1 that a technician placed: no calibration of this lane (notCalibrated).
    Check(world.desk->MarkInForce() == RecalibrationMarkState::not_calibrated, "quit: the mark in force of a technician's revision is notCalibrated");
    Check(world.ToResult(), "quit: the result is reached");
    Check(world.PressDecide(RecalibrationDecision::quit), "quit: quit is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "quit: the flow ends after the composite");
    Check(world.ticks.resume_live == 2 && !world.ticks.condition_written, "quit: Live is asked for after the composite, and no revision was written");
    // #304: a quit composes with no write, so the session is not told to read the condition again (it keeps the condition it read).
    Check(!world.ticks.condition_may_be_written, "quit: no revision may have been placed");
    Check(Snapshot(world.Settings()) == world.Initial(), "quit: the settings folder is as it was");
    Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided, "quit: the composite is made, for the purpose calibration_decided");
    if (world.ticks.composed) {
        bool mark_row = false;
        for (const auto& row : world.ticks.composed->first.rows) mark_row = mark_row || row.kind == "calibrationMark";
        Check(!mark_row, "quit: a calibration that no one marked says nothing of a check");
        const auto idle = world.desk->StateOf(world.facts);
        Check(!idle.rows.empty() && idle.rows.front().text == RecalibrationQuitText(), "quit: the idle screen says that the calibration was quit");
        CheckDeskCompositeRows(world.ticks.composed->first, RecalibrationQuitText(), false, "quit");
    }
    Check(!Exists(world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json"), "quit: and keeps no record of one");
    std::string agent_sha;
    CheckDecidedAgainstWindow(world, "quit", false, &agent_sha);
    summary.push_back("desk quit composite=" + agent_sha);
}

// The same two decisions with C drawn at a position set by hand when the shots were asked for. "Quit" leaves the condition as it was, so the
// position of the shot reaches the composite of both screens; "use unchecked" writes a new revision, so the condition that the position belongs to is
// replaced and neither screen gives the hand position (it is dropped with the condition it belonged to); both give the new revision's own position
// instead. A drawing shot that only a deadline stopped is
// TestDeskStoppedDrawing (no hand position) and, at a hand position, agent_stage4_live_agreement_calibrated_tests.cpp.
void TestDeskDecidedAtAHandPosition(std::vector<std::string>& summary) {
    {
        DriveWorld world(800, true);
        Check(world.PositionAtShot().has_value() && world.PositionAtShot()->source == m2e::ConfirmedPositionSource::manual, "quit at a hand position: the shots were asked for at a hand position");
        Check(world.ToResult(), "quit at a hand position: the result is reached");
        Check(world.PressDecide(RecalibrationDecision::quit), "quit at a hand position: quit is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "quit at a hand position: the flow ends after the composite");
        Check(Snapshot(world.Settings()) == world.Initial() && !world.ticks.condition_written, "quit at a hand position: the settings folder is as it was");
        Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided, "quit at a hand position: the composite is made for the purpose calibration_decided");
        std::string agent_sha;
        CheckDecidedAgainstWindow(world, "quit-at-a-hand-position", true, &agent_sha);
        if (const auto review = AgentCompositeReview(world)) {
            const auto recorded = RecordedPosition(*review);
            Check(!recorded.has_value() || recorded->source == m2e::ConfirmedPositionSource::manual,
                "quit at a hand position: a position that the report records is the hand position of the shot");
        }
        summary.push_back("desk quit at a hand position composite=" + agent_sha);
    }
    {
        DriveWorld world(900, true);
        Check(world.ToResult(), "use at a hand position: the result is reached");
        Check(world.PressDecide(RecalibrationDecision::use_unchecked), "use at a hand position: use unchecked is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "use at a hand position: the flow ends after the writing and the composite");
        Check(world.ticks.condition_written, "use at a hand position: a revision was written");
        Check(Active(world.Settings()).has_value() && Active(world.Settings())->file_sha256 != world.ConditionSha(), "use at a hand position: the condition in force is not the one that the position belongs to");
        std::string agent_sha;
        CheckDecidedAgainstWindow(world, "use-at-a-hand-position", true, &agent_sha, true);
        summary.push_back("desk use at a hand position composite=" + agent_sha);
    }
}

// The usual flow of the camera program: nothing was moved by hand, so the shots carry the condition's own position (CaptureSetupFromFrozenView gives a
// registered capture the position of its grant, never none). "Quit" leaves the condition as it was, so the position of the shot (the condition's own
// base pose) reaches the composites of both screens; "use unchecked" writes a revision, so the position of the shot is dropped with the condition that
// it belongs to and both screens give the new revision's own position. The window and the Agent give the same position either way.
void TestDeskDecidedAtTheConditionsOwnPosition(std::vector<std::string>& summary) {
    {
        DriveOptions options;
        options.own_position = true;
        DriveWorld world(1100, options);
        Check(world.PositionAtShot().has_value() && world.PositionAtShot()->source == m2e::ConfirmedPositionSource::fixed_condition,
            "quit at the condition's own position: the shots were asked for at the condition's own position");
        Check(world.ToResult(), "quit at the condition's own position: the result is reached");
        Check(world.PressDecide(RecalibrationDecision::quit), "quit at the condition's own position: quit is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "quit at the condition's own position: the flow ends after the composite");
        Check(Snapshot(world.Settings()) == world.Initial() && !world.ticks.condition_written, "quit at the condition's own position: the settings folder is as it was");
        std::string agent_sha;
        CheckDecidedAgainstWindow(world, "quit-at-the-conditions-own-position", true, &agent_sha, true);
        summary.push_back("desk quit at the condition's own position composite=" + agent_sha);
    }
    {
        DriveOptions options;
        options.own_position = true;
        DriveWorld world(1200, options);
        Check(world.ToResult(), "use at the condition's own position: the result is reached");
        Check(world.PressDecide(RecalibrationDecision::use_unchecked), "use at the condition's own position: use unchecked is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "use at the condition's own position: the flow ends after the writing and the composite");
        Check(world.ticks.condition_written, "use at the condition's own position: a revision was written");
        Check(Active(world.Settings()).has_value() && Active(world.Settings())->file_sha256 != world.ConditionSha(), "use at the condition's own position: the condition in force is not the one that the position belongs to");
        std::string agent_sha;
        CheckDecidedAgainstWindow(world, "use-at-the-conditions-own-position", true, &agent_sha, true);
        summary.push_back("desk use at the condition's own position composite=" + agent_sha);
    }
}

// The condition that the desk wrote is what the session reads next: the settings folder after a "use" is read with the reader that the v2 session
// calls at each start of the live view (ReadAgentCondition), and with the reader that the handover to the v3 session uses (ReadConditionV3InForce).
// Both give the revision that was written, the placement it carries and its camera order. This is the written-then-read-back part of the chain
// only: the v3 session and the v2 session are not built here (this scene has no fake cameras; they are built in agent_stage3_session_tests.cpp and
// agent_stage2_host_tests.cpp, which have no desk that writes). What holds the links around it: the tick of a write has the v3 session make stage
// 2 forget the condition (agent_stage3_session_tests.cpp, TestRigLayoutFollowsACalibrationWithoutAStartOfLive: `rig_forgets`), and the real stage 2 session says the placement
// calibrated after ForgetRigCondition (agent_rig_layout_tests.cpp, ViewFollowsANewConditionWithoutAStartOfLive, with the files copied in place of a
// write). One test through all four needs a program that links the stage 2 harness (fake cameras, agent_stage2_harness.hpp) and this desk's
// boundaries together; the two sets of helpers define the same names, so it is a new program with its own build target (#304 U6).
void TestDeskWrittenConditionIsReadBack(std::vector<std::string>& summary) {
    DriveWorld world(1300);
    Check(world.ToResult(), "written then read back: the result is reached");
    Check(world.PressDecide(RecalibrationDecision::use_unchecked), "written then read back: use unchecked is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "written then read back: the flow ends after the writing");
    Check(world.ticks.condition_written, "written then read back: a revision was written");
    const auto in_force = Active(world.Settings());
    Check(in_force.has_value() && in_force->file_sha256 != world.ConditionSha(), "written then read back: the condition in force is the new revision");
    if (!in_force) return;
    const auto handover = ReadConditionV3InForce(world.Settings(), ps::Hash());
    Check(handover.has_value() && handover->file_sha256 == in_force->file_sha256, "written then read back: the handover reader gives the written revision");
    const auto read = ReadAgentCondition(world.Settings(), ps::Hash());
    Check(read.Read() && read.sha256 == in_force->file_sha256, "written then read back: the session's reader gives the written revision");
    Check(read.rig.placement == m2e::PlacementOfCondition(in_force->condition) && !read.rig.provisional,
        "written then read back: the placement is the one the written condition carries, and it is drawn as it is");
    Check(read.camera_order.has_value() && *read.camera_order == (std::vector<std::string>{"CAM-A", "CAM-B"}),
        "written then read back: the order of the cameras is the condition's own");
    // The view of the placement that the real stage 2 session gives after the handoff (ForgetRigCondition, then RigView, wpd_camera_agent_v2_session.hpp)
    // is made from this same reader, given the placement now: calibrated is `!provisional && code != layout_uncovered`. Here the reader is run on
    // the folder that the desk wrote, with the placement now given as the host gives it, so the part of the chain after the write that this scene
    // can reach is held; the session itself is not built here (see the comment above).
    {
        const auto placement_now = m2e::PlacementOfCondition(in_force->condition);
        const auto probe = ReadAgentCondition(world.Settings(), ps::Hash(), {}, placement_now);
        Check(probe.code == AgentConditionCode::read && !probe.rig.provisional && probe.rig.placement == placement_now &&
                probe.code != AgentConditionCode::layout_uncovered && probe.sha256 == in_force->file_sha256,
            "written then read back: the stage 2 session's view of the placement now says calibrated, from the revision the desk wrote");
    }
    summary.push_back("desk written condition read back sha=" + read.sha256);
}

// One more revision on top of the one in force, as another tool leaves it while a result is on the screen: a hand adjustment, written the way the
// scene of the mark tests writes it (a revision of the kind manual_adjustment carries the entered values and the largest seam displacement and no
// member of another kind).
void AddRevisionOnTopOfTheOneInForce(const fs::path& settings) {
    const auto base = Active(settings);
    if (!base) throw std::runtime_error("the settings hold a revision in force");
    auto next = base->condition;
    next.revision.sequence = base->condition.revision.sequence + 1;
    next.revision.parent_sha256 = base->file_sha256;
    next.revision.change = {};
    next.revision.change.kind = m2e::FixedCompositeRevisionKind::manual_adjustment;
    next.revision.change.entered = m2e::FixedCompositeRevisionChangeV3::Entered{1, 0, 0};
    next.revision.change.maximum_seam_displacement_px = 1;
    m2e::WriteFixedCompositeConditionV3(settings / std::string(m2e::kFixedCompositeRevisionFolderName), next);
}

// The composite after a decision is made with the condition in force when the composing starts, whichever way the person decided (the window reads the
// settings folder then too), and a pair made with a revision other than the one the flow went by says which. Three scenes, each at a position set by
// hand, each again at the condition's own position (what the Agent's shot carries when nothing was moved), and each again with no position drawn
// at the shot (only the window reaches that: a pair shot while no picture of C is drawn). The window's record carries the condition that C was
// drawn with, the selection of the shot, in all three: the line that names the revision does not depend on the position:
//  - "quit" after another revision was written meanwhile (a tool wrote it while the result was on the screen);
//  - "use unchecked" in the same case, which the confirmation refuses (the revision in force is not the candidate's parent);
//  - "use unchecked" whose read-back fails: the revision is placed, the confirmation says it wrote nothing, and the condition in force is the new one.
// The scenes with no position are the ones that a window which took the condition of the shot from the position that it keeps would fail: its
// record would hold no condition, and the pair made with the other revision would say nothing of it.
// The agent used to compose these with the condition of the shot, so its composite named the old revision (and the position of the shot) where the
// window's named the new one.
void TestDeskDecidedAfterTheConditionMoved(std::vector<std::string>& summary) {
    struct Scene {
        const char* slug;
        const char* words;
        RecalibrationDecision decision;
        bool read_back_fails;
        const char* reason;   // the confirmation's reason of the sentence on the `calibration` row; empty for quit
        enum class AtShot { hand, own, none } at_shot;   // the position that C was drawn at when the shots were asked for: by hand, the condition's own, or none
    };
    using A = Scene::AtShot;
    const std::array<Scene, 9> scenes{{
        {"quit-after-a-revision", "quit after another revision was written", RecalibrationDecision::quit, false, "", A::hand},
        {"use-refused-by-a-revision", "use unchecked after another revision was written", RecalibrationDecision::use_unchecked, false, "condition-changed", A::hand},
        {"use-readback-fails", "use unchecked whose read-back fails", RecalibrationDecision::use_unchecked, true, "readback-failed", A::hand},
        {"quit-after-a-revision-own-position", "quit after another revision was written, the condition's own position drawn", RecalibrationDecision::quit, false, "", A::own},
        {"use-refused-by-a-revision-own-position", "use unchecked after another revision was written, the condition's own position drawn",
            RecalibrationDecision::use_unchecked, false, "condition-changed", A::own},
        {"use-readback-fails-own-position", "use unchecked whose read-back fails, the condition's own position drawn", RecalibrationDecision::use_unchecked, true,
            "readback-failed", A::own},
        {"quit-after-a-revision-no-position", "quit after another revision was written, no position drawn", RecalibrationDecision::quit, false, "", A::none},
        {"use-refused-by-a-revision-no-position", "use unchecked after another revision was written, no position drawn", RecalibrationDecision::use_unchecked, false,
            "condition-changed", A::none},
        {"use-readback-fails-no-position", "use unchecked whose read-back fails, no position drawn", RecalibrationDecision::use_unchecked, true, "readback-failed", A::none},
    }};
    unsigned number = 1500;
    for (const auto& scene : scenes) {
        const std::string label = scene.words;
        DriveOptions options;
        options.hand_position = scene.at_shot == A::hand;
        options.own_position = scene.at_shot == A::own;
        options.read_back_fails = scene.read_back_fails;
        DriveWorld world(number, options);
        number += 2;
        Check(world.ToResult(), label + ": the result is reached");
        const std::string at_shot = world.ConditionSha();
        // The window and the agent name the same condition as the one of the shot, with a position drawn or none: the window's record takes it from the
        // selection of the shot, the agent's shot names it from its setup's selection.
        Check(world.PositionAtShot().has_value() == (scene.at_shot != A::none), label + ": the shots were asked for with the position that the scene names");
        Check(!world.ConditionAtShot().empty() && world.ConditionAtShot() == at_shot &&
                world.Shot(WpdAgentCapturePurpose::calibration_drawing).condition_sha256 == world.ConditionAtShot(),
            label + ": the condition of the shot is the same for the window's record and the agent's shot");
        if (!scene.read_back_fails) {
            try {
                AddRevisionOnTopOfTheOneInForce(world.Settings());
            } catch (const std::exception& error) {
                Check(false, label + ": the second revision could not be written: " + error.what());
            }
        }
        Check(world.PressDecide(scene.decision), label + ": the decision is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends after the composite");
        Check(!world.ticks.condition_written, label + ": the desk says that it wrote no revision");
        // #304: a read-back that failed may come after the revision was placed (here it was: the revision in force is a second one), so the
        // session is told to read the condition again. A use refused because the revision in force changed, and a quit, stop before writing.
        Check(world.ticks.condition_may_be_written == scene.read_back_fails,
            label + ": the desk says that a revision may have been placed exactly when the read-back failed");
        const auto in_force = Active(world.Settings());
        Check(in_force.has_value() && in_force->condition.revision.sequence == 2 && in_force->file_sha256 != at_shot,
            label + ": the condition in force is a second revision, not the one of the shot");
        Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided &&
            world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite, label + ": the composite is made, for the purpose calibration_decided");
        const auto agent = AgentCompositeReview(world);
        Check(agent.has_value() && agent->fixed_composite_registration.has_value(), label + ": the agent's composite has a report that names its registration");
        if (agent && agent->fixed_composite_registration && in_force)
            Check(agent->fixed_composite_registration->condition_sha256 == in_force->file_sha256 && agent->fixed_composite_registration->condition_sequence == 2,
                label + ": the agent's composite was made with the revision in force, not the one of the shot");
        // The line that names the revision: one row, in the shared sentence, with the number of the revision in force.
        std::size_t lines = 0;
        std::string line_text;
        std::string calibration_text;
        if (world.ticks.composed) {
            for (const auto& row : world.ticks.composed->first.rows) {
                if (row.kind == "calibrationRevision") {
                    ++lines;
                    line_text = row.text;
                }
                if (row.kind == "calibration") calibration_text = row.text;
            }
        }
        Check(lines == 1 && line_text == RecalibrationComposedOnInForceRevisionText(2), label + ": the result says once which revision the pair was made with");
        if (scene.reason[0] != '\0') Check(calibration_text == RecalibrationNotConfirmedText(scene.reason), label + ": the row `calibration` says why nothing was written");
        // The composite is the window's of the same pair: the same JPEG, the same revision in the report, the same line, and the new revision's own
        // position in place of the hand position of the shot (the condition that it belongs to is not in force any more).
        std::string agent_sha;
        CheckDecidedAgainstWindow(world, scene.slug, true, &agent_sha, true);
        summary.push_back(std::string("desk decided after the condition moved ") + scene.slug + " composite=" + agent_sha + " revision=" + (in_force ? in_force->file_sha256 : std::string{}));
    }
}

// A revision that another tool wrote beyond the range of the condition's envelope, on top of the one in force: a hand adjustment may be written
// beyond the range (the writer does not hold it there), but no reader that draws with the condition uses it.
void AddOutOfRangeRevisionOnTopOfTheOneInForce(const fs::path& settings) {
    const auto base = Active(settings);
    if (!base) throw std::runtime_error("the settings hold a revision in force");
    auto next = base->condition;
    next.revision.sequence = base->condition.revision.sequence + 1;
    next.revision.parent_sha256 = base->file_sha256;
    next.revision.change = {};
    next.revision.change.kind = m2e::FixedCompositeRevisionKind::manual_adjustment;
    next.revision.change.entered = m2e::FixedCompositeRevisionChangeV3::Entered{1, 0, 0};
    next.revision.change.maximum_seam_displacement_px = 1;
    next.base_pose.tx_mm = std::abs(base->condition.base_pose.tx_mm) + base->condition.registration.envelope.position_mm + 10.0;
    m2e::WriteFixedCompositeConditionV3(settings / std::string(m2e::kFixedCompositeRevisionFolderName), next);
}

// The start of the log lines that the desk writes about the composite after a decision.
const std::string kDecidedLogPrefix = "recalibration_decided_composite ";

// A condition that the window's reader refuses is not the condition that the desk composes with either. The desk reads the condition in force with
// the reader of the Agent's own capture and of the window (ReadConditionV3InForce, which is SelectFixedComposite), so what that reader refuses is
// "could not be read" for the desk as well: the pair is made with the condition of the shot, and the result names no revision that the reader
// refused. Two scenes, each with no position drawn at the shot and "quit" as the decision, while another tool changes the settings:
//  - a revision written beyond the range of the envelope (the window refuses the condition: pose_outside_envelope);
//  - a condition file placed beside the revisions, which makes two sources (the window refuses it: condition_invalid).
// The desk used to read the revision in force alone (LoadActiveFixedCompositeRevisionV3): it composed with either of these and named the revision.
// Where the two screens still differ is the pair that cannot be composed at all: the window composes none, and the desk's pair is made on the
// condition of the shot (as for a condition that cannot be read).
void TestDeskDecidedWithARefusedCondition(std::vector<std::string>& summary) {
    struct Scene {
        const char* slug;
        const char* words;
        bool two_sources;                    // a condition file beside the revisions; otherwise a revision beyond the range
        m2e::FixedCompositeSkip skip;        // why the window's reader refuses the settings
    };
    const std::array<Scene, 2> scenes{{
        {"refused-out-of-range", "quit after a revision beyond the range was written", false, m2e::FixedCompositeSkip::pose_outside_envelope},
        {"refused-two-sources", "quit after a condition file was placed beside the revisions", true, m2e::FixedCompositeSkip::condition_invalid},
    }};
    unsigned number = 1700;
    for (const auto& scene : scenes) {
        const std::string label = scene.words;
        DriveWorld world(number);
        number += 2;
        Check(world.ToResult(), label + ": the result is reached");
        Check(!world.PositionAtShot().has_value(), label + ": no position was drawn at the shot");
        const std::string at_shot = world.ConditionAtShot();
        try {
            if (scene.two_sources) {
                std::ofstream placed(world.Settings() / m2e::kFixedCompositeConditionName, std::ios::binary | std::ios::trunc);
                placed << "{}";
            } else {
                AddOutOfRangeRevisionOnTopOfTheOneInForce(world.Settings());
            }
        } catch (const std::exception& error) {
            Check(false, label + ": the settings could not be changed: " + error.what());
        }
        // The two readers: the window's (SelectFixedComposite) and the desk's refuse the settings alike.
        const auto selection = m2e::SelectFixedComposite(world.Settings() / m2e::kFixedCompositeConditionName, ps::Hash());
        Check(!selection.loaded.has_value() && selection.reason == scene.skip, label + ": the window's reader refuses the condition in force");
        Check(!ReadConditionV3InForce(world.Settings(), ps::Hash()).has_value(), label + ": the desk's reader refuses it as well");
        Check(world.PressDecide(RecalibrationDecision::quit), label + ": quit is taken");
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends after the composite");
        Check(!world.ticks.condition_written, label + ": the desk says that it wrote no revision");
        // The window composes nothing with a condition that it refuses, and says why.
        const auto window = ComposePairWithSelection(selection, m2e::StillReviewRequest{}, std::nullopt, std::nullopt, false, true);
        Check(!window.review.has_value() && window.skip == scene.skip, label + ": the window's assembly composes nothing and says why");
        // The desk made its pair with the condition of the shot, and the result names no revision that the reader refused.
        std::size_t revision_lines = 0;
        if (world.ticks.composed)
            for (const auto& row : world.ticks.composed->first.rows)
                if (row.kind == "calibrationRevision") ++revision_lines;
        Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided &&
                world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite && revision_lines == 0,
            label + ": the desk's composite names no revision that the reader refused");
        const auto agent = AgentCompositeReview(world);
        Check(agent.has_value() && agent->fixed_composite_registration.has_value() && agent->fixed_composite_registration->condition_sha256 == at_shot &&
                agent->fixed_composite_registration->condition_sequence == 1,
            label + ": the desk's composite was made with the condition of the shot, not with the revision that the reader refused");
        // What the desk says of the condition that it could not read, with the mark of the shot's own condition (the one that its mark was read
        // for: the session's condition did not move here, so that mark is the composite's): the log says once that the condition in force was not
        // read, no sentence names a revision (the row `calibration` is the quit's own), and the composite says nothing of the mark because the
        // shot's own condition is not calibrated by us (notCalibrated). Where the mark is not the shot's, see TestDeskDecidedWithAnUnreadableCondition.
        const auto log = world.LogCopy();
        Check(std::count(log.begin(), log.end(), kDecidedLogPrefix + "condition_reread=0") == 1, label + ": the log says once that the condition in force was not read");
        Check(std::count(log.begin(), log.end(), kDecidedLogPrefix + "condition_revision_matches=0") == 0, label + ": the log does not say that the mark is not the condition's");
        std::string calibration_text;
        std::size_t mark_rows = 0;
        if (world.ticks.composed)
            for (const auto& row : world.ticks.composed->first.rows) {
                if (row.kind == "calibration") calibration_text = row.text;
                if (row.kind == "calibrationMark") ++mark_rows;
            }
        Check(calibration_text == RecalibrationQuitText(), label + ": the row `calibration` is the quit's own sentence, not the one of an earlier calibration");
        Check(mark_rows == 0 && !Exists(world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json"),
            label + ": the mark of the shot's own condition is notCalibrated and the composite says nothing of it");
        summary.push_back(std::string("desk decided with a refused condition ") + scene.slug + " composite=" + (agent ? agent->jpeg_sha256 : std::string{}));
    }
}

// A composite that the flow makes without writing a revision (quit, and a drawing pair that only the deadline stopped) takes the mark that the
// desk read, and says it. The mark is the composite's only when it was read for the condition that the composite is made with. The composite is made
// with the condition in force when the composing began, or with the shot's own when the reader refused or could not read it; the mark was read for
// the condition that the desk kept with the mark (RefreshMark). When that is not known to be the same condition, the mark is `unknown`, on the
// side of "unchecked": the row `calibrationMark`, the record in the drawing's run and the log say so with the sentences that already exist. Output
// is never stopped: the composite is made in every scene.
//
// The scenes put a stand-in mark under the desk (DriveOptions::first_mark) and move the session's condition by hand: the facts' condition and a
// new reading of the mark for it, the two things the host does when the session reads another condition. In the product this cannot happen while
// a result is on the screen: the flow holds Live then and refuses a press that would read another condition, so a session condition that moves
// under an open flow is never given to the desk. The scenes whose session moved therefore hold the desk's own guard (a mark that was not read for
// the composite's condition is `unknown`), not a path that the product can take. The scenes that do not move it are the product's.
void TestDeskDecidedWithAnUnreadableCondition(std::vector<std::string>& summary) {
    enum class Way { quit, stopped_drawing };
    struct Scene {
        const char* slug;
        const char* words;
        Way way;
        bool unreadable;                              // another tool wrote a revision beyond the range: the desk's reader refuses the settings
        bool session_moved;                           // the session had read another condition than the shot's, and the mark was read again for it
        bool session_condition_unknown;               // the session names no condition
        RecalibrationMarkState stand_in;              // what the desk's reader of the mark answers
        std::optional<RecalibrationMarkState> says;   // the state that the composite carries; none: it says nothing of the mark
        std::size_t reread_lines;                     // lines "condition_reread=0"
        std::size_t matches_lines;                    // lines "condition_revision_matches=0"
    };
    using M = RecalibrationMarkState;
    const std::array<Scene, 9> scenes{{
        {"moved-unreadable", "quit, the session moved to another condition, the condition in force cannot be read", Way::quit, true, true, false, M::checked, M::unknown, 1, 0},
        {"moved-unreadable-stopped", "stopped drawing, the session moved to another condition, the condition in force cannot be read", Way::stopped_drawing, true, true, false,
            M::checked, M::unknown, 1, 0},
        {"moved-readable", "quit, the session moved to another condition, the condition in force is read", Way::quit, false, true, false, M::checked, M::unknown, 0, 1},
        {"unknown-session-unreadable", "quit, the session names no condition, the condition in force cannot be read", Way::quit, true, false, true, M::checked, M::unknown, 1, 0},
        {"unmoved-unreadable-checked", "quit, the mark was read for the shot's condition (checked), the condition in force cannot be read", Way::quit, true, false, false,
            M::checked, std::nullopt, 1, 0},
        {"unmoved-unreadable-unchecked", "quit, the mark was read for the shot's condition (unchecked), the condition in force cannot be read", Way::quit, true, false, false,
            M::unchecked, M::unchecked, 1, 0},
        {"unmoved-unreadable-unchecked-stopped", "stopped drawing, the mark was read for the shot's condition (unchecked), the condition in force cannot be read",
            Way::stopped_drawing, true, false, false, M::unchecked, M::unchecked, 1, 0},
        {"unmoved-readable-checked", "quit, the condition in force is read and is the shot's, the mark was read for it (checked)", Way::quit, false, false, false,
            M::checked, std::nullopt, 0, 0},
        {"unmoved-readable-unchecked", "quit, the condition in force is read and is the shot's, the mark was read for it (unchecked)", Way::quit, false, false, false,
            M::unchecked, M::unchecked, 0, 0},
    }};
    unsigned number = 1800;
    for (const auto& scene : scenes) {
        const std::string label = scene.words;
        DriveOptions options;
        options.first_mark = scene.stand_in;
        DriveWorld world(number, options);
        number += 2;
        const std::string at_shot = world.ConditionAtShot();
        Check(!at_shot.empty(), label + ": the shots are taken under a condition v3");
        std::optional<WpdAgentCalibrationShot> deadline_shot;
        if (scene.way == Way::quit) {
            Check(world.ToResult(), label + ": the result is reached");
        } else {
            Check(world.PressOpen() && world.PressShoot(RecalibrationShot::mat), label + ": the first shot is asked for");
            world.EndShot(WpdAgentCapturePurpose::calibration_mat);
            Check(world.PressShoot(RecalibrationShot::drawing), label + ": the second shot is asked for");
            deadline_shot = world.Shot(WpdAgentCapturePurpose::calibration_drawing);
            deadline_shot->end = WpdAgentCalibrationShotEnd::stopped_after_originals;
            deadline_shot->past_deadline = true;
        }
        if (scene.unreadable) {
            try {
                AddOutOfRangeRevisionOnTopOfTheOneInForce(world.Settings());
            } catch (const std::exception& error) {
                Check(false, label + ": the settings could not be changed: " + error.what());
            }
        }
        Check(ReadConditionV3InForce(world.Settings(), ps::Hash()).has_value() == !scene.unreadable,
            label + (scene.unreadable ? ": the desk's reader refuses the condition in force" : ": the desk's reader reads the condition in force"));
        // The shot is taken: from here the session's own condition moves, as the host's facts say it.
        if (scene.session_moved) world.facts.flow.condition_sha256 = std::string(64, 'b');
        if (scene.session_condition_unknown) world.facts.flow.condition_sha256.clear();
        if (scene.session_moved || scene.session_condition_unknown) world.desk->RefreshMark(world.facts.flow.condition_sha256);
        if (scene.way == Way::quit) {
            Check(world.PressDecide(RecalibrationDecision::quit), label + ": quit is taken");
        } else {
            if (world.desk->ShotEnded(*deadline_shot, world.facts)) ++world.ticks.resume_live;
            Check(world.desk->Phase() == RecalibrationPhase::composing, label + ": the pair is composed, not calculated");
        }
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends after the composite");
        Check(!world.ticks.condition_written, label + ": the desk says that it wrote no revision");
        // Output is not stopped: the composite is made, with the condition of the shot when the reader could not read, and offered for output.
        const auto purpose = scene.way == Way::quit ? WpdAgentCapturePurpose::calibration_decided : WpdAgentCapturePurpose::calibration_drawing;
        Check(world.ticks.composed.has_value() && world.ticks.composed->second == purpose && world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite,
            label + ": a composite is made, for the purpose of the flow's end");
        if (!world.ticks.composed) continue;
        const auto& result = world.ticks.composed->first;
        Check(std::find(result.choices.begin(), result.choices.end(), WpdAgentV3Choice::Output) != result.choices.end(), label + ": the composite can be output");
        const auto agent = AgentCompositeReview(world);
        Check(agent.has_value() && agent->fixed_composite_registration.has_value() && agent->fixed_composite_registration->condition_sha256 == at_shot &&
                agent->fixed_composite_registration->condition_sequence == 1,
            label + ": the composite was made with the condition of the shot");
        // The rows: the mark is the shared sentence of an unchecked calibration with no new sentence; the row `calibration` is the flow's own,
        // never the sentence of an earlier calibration after a writing; no row names a revision.
        std::size_t mark_rows = 0, revision_rows = 0;
        std::string mark_text, calibration_text;
        for (const auto& row : result.rows) {
            if (row.kind == "calibrationMark") {
                ++mark_rows;
                mark_text = row.text;
            }
            if (row.kind == "calibration") calibration_text = row.text;
            if (row.kind == "calibrationRevision") ++revision_rows;
        }
        Check(calibration_text == (scene.way == Way::quit ? RecalibrationQuitText() : RecalibrationNotCalibratedText(false)),
            label + ": the row `calibration` is the sentence of the flow's end");
        Check(revision_rows == 0, label + ": no row names a revision");
        Check(mark_rows == (scene.says ? 1U : 0U), label + (scene.says ? ": the row of the mark is there, once" : ": the composite says nothing of the mark"));
        if (scene.says) Check(mark_text == RecalibrationComposedOnUncheckedRow(*scene.says).value_or(std::string{"-"}), label + ": the row of the mark is the shared sentence");
        // The record in the drawing's run, and the log.
        const auto record = world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json";
        if (scene.says) {
            Check(Exists(record) && ReadAll(record) == wpd_agent_recalibration_desk_detail::ComposedOnUncheckedRecordText(*scene.says),
                label + ": the record of the drawing's run says " + std::string(RecalibrationMarkStateCode(*scene.says)));
        } else {
            Check(!Exists(record), label + ": no record of an unchecked calibration is kept");
        }
        const auto log = world.LogCopy();
        const std::string said = scene.says ? kDecidedLogPrefix + "composed_on_unchecked=1 mark_state=" + std::string(RecalibrationMarkStateCode(*scene.says)) +
            " camera_operations=0" : std::string{};
        std::size_t said_lines = 0, said_any = 0, not_recorded = 0, reread_lines = 0, matches_lines = 0;
        for (const auto& entry : log) {
            if (!said.empty() && entry == said) ++said_lines;
            if (entry.starts_with(kDecidedLogPrefix + "composed_on_unchecked=1")) ++said_any;
            if (entry == kDecidedLogPrefix + "composed_on_unchecked_record=0") ++not_recorded;
            if (entry == kDecidedLogPrefix + "condition_reread=0") ++reread_lines;
            if (entry == kDecidedLogPrefix + "condition_revision_matches=0") ++matches_lines;
        }
        Check(said_lines == (scene.says ? 1U : 0U) && said_any == said_lines, label + ": the log says the mark of the composite once, in the window's line, or not at all");
        Check(not_recorded == 0, label + ": the record could be written");
        Check(reread_lines == scene.reread_lines, label + ": the log says " + std::to_string(scene.reread_lines) + " time(s) that the condition in force was not read");
        Check(matches_lines == scene.matches_lines, label + ": the log says " + std::to_string(scene.matches_lines) + " time(s) that the mark is not the condition's");
        for (const auto& entry : log) {
            if (!entry.starts_with(kDecidedLogPrefix + "condition_")) continue;
            Check(std::ranges::all_of(entry, [](char c) { return static_cast<unsigned char>(c) < 0x80; }) && entry.find('/') == std::string::npos &&
                    entry.find(":\\") == std::string::npos,
                label + ": the line of the log about the condition holds ASCII words only");
        }
        summary.push_back(std::string("desk composed without a writing, ") + scene.slug + " mark=" + (scene.says ? std::string(RecalibrationMarkStateCode(*scene.says)) : std::string{"-"}) +
            " composite=" + (agent ? agent->jpeg_sha256 : std::string{}));
    }
}

// The one rule of the position of the decided pair (DecidedPairPosition, which the Agent's desk and the window both call), written out case by case:
// the position of the shot while the condition in force is the one the shot was taken under; the condition in force's own position when that condition
// was replaced; none when nothing was drawn or no condition is in force. The sentence of the line that names the revision is made once and says
// nothing when nothing differs.
void TestDecidedPairPositionAndRevisionLine() {
    Sandbox sandbox;
    const auto settings = MakeSettingsIn(sandbox.Settings(), false);
    const auto selection = m2e::SelectFixedComposite(settings / m2e::kFixedCompositeConditionName, ps::Hash());
    const auto* loaded = selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) : nullptr;
    Check(loaded != nullptr, "the position rule: the settings hold a condition v3");
    if (!loaded) return;
    const std::string in_force_sha = loaded->file_sha256;
    const std::string other_sha(64, 'e');
    const auto hand = HandPositionOf(*loaded);
    auto hand_of_other = hand;
    hand_of_other.condition_sha256 = other_sha;
    enum class Gives { none, the_position_of_the_shot, the_conditions_own };
    struct Case {
        const char* name;
        std::string shot_sha;
        std::optional<m2e::ConfirmedPosition> position;
        Gives gives;
    };
    const std::array<Case, 8> cases{{
        {"the shot under the condition in force, with its position", in_force_sha, hand, Gives::the_position_of_the_shot},
        {"the shot under the condition in force, no position drawn", in_force_sha, std::nullopt, Gives::none},
        {"the shot under another condition, with its position (the condition was replaced)", other_sha, hand_of_other, Gives::the_conditions_own},
        {"the shot under another condition, no position drawn (the condition was replaced)", other_sha, std::nullopt, Gives::the_conditions_own},
        {"the shot's condition not known, the position is of the condition in force", "", hand, Gives::the_position_of_the_shot},
        {"the shot's condition not known, the position is of another condition", "", hand_of_other, Gives::the_conditions_own},
        {"the shot's condition not known, no position", "", std::nullopt, Gives::none},
        {"the shot under the condition in force, a position of another condition", in_force_sha, hand_of_other, Gives::none},
    }};
    for (const auto& c : cases) {
        const auto given = DecidedPairPosition(c.shot_sha, c.position, loaded);
        const std::string label = std::string("the position rule: ") + c.name;
        switch (c.gives) {
        case Gives::none:
            Check(!given.has_value(), label + ": none is given");
            break;
        case Gives::the_position_of_the_shot:
            Check(given.has_value() && SameRecordedPosition(given, c.position), label + ": the position of the shot is given as it was");
            break;
        case Gives::the_conditions_own:
            Check(IsOwnPositionOf(given, *loaded), label + ": the condition in force's own position is given");
            break;
        }
        WindowRecord record;
        record.position = c.position;
        record.condition_sha256 = c.shot_sha;
        Check(SameRecordedPosition(RecalibrationDecidedPosition(record, selection), given), label + ": the window's function gives the same");
        Check(!DecidedPairPosition(c.shot_sha, c.position, nullptr).has_value(), label + ": no condition in force gives none");
    }
    {
        const auto own = ConditionOwnConfirmedPosition(*loaded);
        Check(IsOwnPositionOf(own, *loaded) && own.mapping.surface.IsZero() && !own.mapping.parallax.has_value(), "the position rule: the condition's own position is the base pose, with no surface and no layer two");
        try {
            m2e::ValidateConfirmedPosition(own);
        } catch (const std::exception& error) {
            Check(false, std::string("the position rule: a report can carry the condition's own position: ") + error.what());
        }
    }
    const std::string first(64, '1');
    const std::string second(64, '2');
    Check(!RecalibrationDecidedRevisionRow(first, first, 4).has_value(), "the revision line: the revision that was expected says nothing");
    Check(!RecalibrationDecidedRevisionRow({}, second, 4).has_value(), "the revision line: nothing expected says nothing");
    Check(!RecalibrationDecidedRevisionRow(first, {}, 4).has_value(), "the revision line: nothing in force says nothing");
    const auto line = RecalibrationDecidedRevisionRow(first, second, 4);
    Check(line.has_value() && *line == RecalibrationComposedOnInForceRevisionText(4), "the revision line: another revision in force is named once, in the shared sentence");
    Check(RecalibrationComposedOnInForceRevisionText(4) == "図面の写真は、いま有効な校正（改訂 4）で合成しました。", "the revision line: the words");
    Check(RecalibrationComposedOnInForceRevisionText(4).find(first) == std::string::npos && RecalibrationComposedOnInForceRevisionText(4).find("CAM") == std::string::npos,
        "the revision line: no digest and no camera name in it");
}

void TestDeskRetake() {
    DriveWorld world(600);
    Check(world.ToResult(), "retake: the result is reached");
    const auto resumed = world.ticks.resume_live;
    Check(world.PressDecide(RecalibrationDecision::retake) && world.desk->Phase() == RecalibrationPhase::guide, "retake: back to the guide");
    Check(world.ticks.resume_live == resumed + 1, "retake: Live is asked for once");
    Check(Snapshot(world.Settings()) == world.Initial(), "retake: the settings folder is as it was");
    Check(!Exists(world.DrawingRun().Path() / "review"), "retake: no composite is made of the drawing's pair");
    Check(!world.ticks.composed.has_value(), "retake: no composite is given");
}

void TestDeskAbort() {
    DriveWorld world(700);
    Check(world.PressOpen() && world.PressShoot(RecalibrationShot::mat), "abort: the first shot");
    world.EndShot(WpdAgentCapturePurpose::calibration_mat);
    Check(world.PressShoot(RecalibrationShot::drawing), "abort: the second shot");
    world.HoldJob(true);
    world.EndShot(WpdAgentCapturePurpose::calibration_drawing);
    Check(world.desk->Phase() == RecalibrationPhase::computing, "abort: the job runs");
    Check(world.Press(RecalibrationFlowEvent::Abort(world.Serial())), "abort: the stop is taken");
    Check(!world.desk->Judge(RecalibrationFlowEvent::Abort(world.Serial()), world.facts).accepted, "abort: a second stop is refused");
    world.HoldJob(false);
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "abort: the flow ends without a result");
    Check(world.ticks.resume_live == 2, "abort: Live is asked for once more, after the job was stopped");
    Check(Snapshot(world.Settings()) == world.Initial(), "abort: the settings folder is as it was");
    Check(!world.ticks.composed.has_value() && !Exists(world.DrawingRun().Path() / "review"), "abort: nothing is composed");
}

// A job that could not start (three findings that a caller's mistake makes: the live view was not stopped, the record folder was taken, the record
// folder is among the settings) is said with the two sentences of the development window, for each of the three codes: the verdict line and
// RecalibrationNotStartedText, and after them the note of an unusable result. Neither the sentence that tells a caller what to do nor the codes
// reach the rows. The window's lines and the agent's rows come from the one function RecalibrationDisplayLines (recalibration_job_core.hpp); this
// scene also compares the rows to the lines the window's function gives for an outcome with the same finding, and to the sentences themselves.
void TestDeskJobNotStarted() {
    const std::string verdict_line = "この校正は使えません";
    const std::string not_started = "校正を始められませんでした。技術担当へ知らせてください。前の校正のままです。";
    const std::string unusable_note = "この校正は保存できません。前の校正のままです。";
    Check(RecalibrationVerdictLine(RecalibrationVerdict::unusable) == verdict_line && RecalibrationNotStartedText() == not_started &&
        RecalibrationUnusableNoteText() == unusable_note, "not started: the three sentences are the ones that the window says");
    Check(IsWpdAgentV3DisplayText(verdict_line) && IsWpdAgentV3DisplayText(not_started) && IsWpdAgentV3DisplayText(unusable_note),
        "not started: the pipe takes the sentences as rows");
    struct Scene {
        const char* code;
        unsigned number;
    };
    const Scene scenes[] = {{"live-not-stopped", 1400}, {"staging-exists", 1410}, {"staging-in-settings", 1420}};
    for (const auto& scene : scenes) {
        const std::string label = std::string("not started (") + scene.code + ")";
        DriveOptions options;
        options.settings_read_holds_runs = std::string_view(scene.code) == "staging-in-settings";
        DriveWorld world(scene.number, options);
        Check(world.PressOpen() && world.PressShoot(RecalibrationShot::mat), label + ": the first shot");
        world.EndShot(WpdAgentCapturePurpose::calibration_mat);
        Check(world.PressShoot(RecalibrationShot::drawing), label + ": the second shot");
        if (std::string_view(scene.code) == "live-not-stopped") world.facts.sessions_closed = false;
        if (std::string_view(scene.code) == "staging-exists") fs::create_directories(world.DrawingRun().Path() / "recalibration");
        world.EndShot(WpdAgentCapturePurpose::calibration_drawing);
        Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::result; }, std::chrono::seconds(600)), label + ": the result arrives");
        const auto log = world.LogCopy();
        Check(std::ranges::any_of(log, [&](const std::string& line) { return line.find(std::string("code=") + scene.code) != std::string::npos; }),
            label + ": the job refused with this finding");
        const auto state = world.desk->StateOf(world.facts);
        Check(CheckWpdAgentV3Calibration(state) == nullptr, label + ": the answer keeps the rules of the answer");
        // The development window's lines for an outcome that has this finding.
        RecalibrationJobOutcome mistaken;
        mistaken.verdict = RecalibrationVerdict::unusable;
        mistaken.findings = {RecalibrationFinding{FindingClass::no_candidate, scene.code, ""}};
        mistaken.screen_lines = RecalibrationScreenLines(mistaken.verdict, mistaken.findings, mistaken.facts);
        const auto window = RecalibrationDisplayLines(mistaken);
        Check(window.lines == std::vector<std::string>{verdict_line, not_started} && window.reasons_end == 2, label + ": the window says the two sentences");
        Check(mistaken.screen_lines != window.lines, label + ": the job's own lines for the finding are another sentence, which the window does not say");
        Check(state.rows.size() == 3 && state.rows[0].kind == RecalibrationRowKindCode(RecalibrationRowKind::head) && state.rows[0].text == window.lines[0] &&
            state.rows[1].kind == RecalibrationRowKindCode(RecalibrationRowKind::text) && state.rows[1].text == window.lines[1] &&
            state.rows[2].kind == RecalibrationRowKindCode(RecalibrationRowKind::text) && state.rows[2].text == unusable_note,
            label + ": the rows are the window's two lines, then the note of an unusable result");
        for (const auto& row : state.rows) {
            Check(row.text.find("ライブを止めてから") == std::string::npos && row.text.find("新しいフォルダ") == std::string::npos &&
                row.text.find("設定のフォルダ") == std::string::npos && row.text.find(scene.code) == std::string::npos,
                label + ": no sentence for a caller and no code in a row");
        }
        Check(state.outcome.has_value() && state.outcome->verdict == WpdAgentV3Verdict::Unusable, label + ": the verdict of the answer is unusable");
        Check(Snapshot(world.Settings()) == world.Initial(), label + ": the settings folder is as it was");
        CheckNoNeedles(world, label);
    }
}

// A drawing shot that only the deadline stopped (ADR-0050 (d)): the desk composes the pair with the frozen view of the shot, calculates nothing and
// writes nothing to the settings; its result says that nothing was calibrated. The development window judges such a shot the same way
// (RecalibrationCaptureEndOf) and composes it through its decided pair, so the two composites are the same JPEG.
void TestDeskStoppedDrawing(std::vector<std::string>& summary) {
    DriveWorld world(1000);
    // The settings of the sandbox hold only the revision 1 that a technician placed: no calibration of this lane (notCalibrated), so the
    // composite carries no row of an unchecked calibration. The marks on the side of "unchecked" are TestDeskComposedOnEachMark.
    Check(world.desk->MarkInForce() == RecalibrationMarkState::not_calibrated, "stopped drawing: the mark in force of a technician's revision is notCalibrated");
    Check(world.PressOpen() && world.PressShoot(RecalibrationShot::mat), "stopped drawing: the first shot is asked for");
    world.EndShot(WpdAgentCapturePurpose::calibration_mat);
    Check(world.PressShoot(RecalibrationShot::drawing), "stopped drawing: the second shot is asked for");
    auto shot = world.Shot(WpdAgentCapturePurpose::calibration_drawing);
    shot.end = WpdAgentCalibrationShotEnd::stopped_after_originals;
    shot.past_deadline = true;
    if (world.desk->ShotEnded(shot, world.facts)) ++world.ticks.resume_live;
    Check(world.desk->Phase() == RecalibrationPhase::composing, "stopped drawing: the pair is composed, not calculated");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), "stopped drawing: the flow ends after the composite");
    Check(world.ticks.resume_live == 1, "stopped drawing: Live is asked for after the first shot only");
    Check(Snapshot(world.Settings()) == world.Initial() && !world.ticks.condition_written, "stopped drawing: the settings folder is as it was");
    Check(!Exists(world.DrawingRun().Path() / "recalibration"), "stopped drawing: no job ran on the pair");
    Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_drawing &&
        world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite, "stopped drawing: a composite is made, for the purpose calibration_drawing");
    if (world.ticks.composed) {
        bool not_calibrated = false;
        for (const auto& row : world.ticks.composed->first.rows)
            not_calibrated = not_calibrated || (row.kind == "calibration" && row.text == RecalibrationNotCalibratedText(false));
        Check(not_calibrated, "stopped drawing: the result says that nothing was calibrated, in the sentence that the window shows under its composite");
        CheckDeskCompositeRows(world.ticks.composed->first, RecalibrationNotCalibratedText(false), false, "stopped drawing");
    }
    Check(!Exists(world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json"), "stopped drawing: no record of an unchecked calibration is kept");
    std::string agent_sha;
    CheckDecidedAgainstWindow(world, "stopped-drawing", false, &agent_sha);
    summary.push_back("desk stopped drawing composite=" + agent_sha);
}

// ---- The mark that a composite of the flow carries, for each mark in force (ADR-0050 (b); V3 document "校正の撮影の間と後" and "結果の行") ----
// The composite after a decision and the composite of a drawing pair that only a deadline stopped carry the row calibrationMark when the mark is
// unchecked, lineNotMet or unknown, and the mark is the one of the calibration when the composing began. Neither "quit" nor a stopped drawing
// writes a revision, so that mark is the one in force from the start (a stand-in reader, DriveOptions::first_mark). What each mark gives is
// written here from the document and the window's record, not taken from the desk: the three marks on the side of "unchecked" give the row once,
// the record of the window's state in the drawing's run with the mark's word, and the window's log line once; checked gives none of them.
struct MarkCase {
    RecalibrationMarkState mark;
    const char* word;        // the word of the mark in the record and in the log (the pipe's spelling)
    bool unchecked_side;     // the composite carries calibrationMark
};
const std::array<MarkCase, 4> kMarkCases{{
    {RecalibrationMarkState::unchecked, "unchecked", true},
    {RecalibrationMarkState::line_not_met, "lineNotMet", true},
    {RecalibrationMarkState::unknown, "unknown", true},
    {RecalibrationMarkState::checked, "checked", false},
}};


// The row, the record and the log of a composite of the flow, for one mark (the rows themselves are CheckDeskCompositeRows).
void CheckMarkOfFlowComposite(DriveWorld& world, const MarkCase& mark, const std::string& label) {
    const auto record = world.DrawingRun().Path() / "state" / "composed-on-unchecked-calibration.json";
    Check(Exists(record) == mark.unchecked_side, label + (mark.unchecked_side ? ": the record of an unchecked calibration is in the drawing's run" :
        ": no record of an unchecked calibration is kept"));
    if (mark.unchecked_side && Exists(record)) {
        const auto text = ReadAll(record);
        Check(text.find("\"state\":\"ComposedOnUncheckedCalibration\"") != std::string::npos &&
            text.find("\"errorDetail\":\"" + std::string(mark.word) + "\"") != std::string::npos,
            label + ": the record holds the window's state and the word of the mark");
    }
    if (world.ticks.composed && mark.unchecked_side) {
        const auto sentence = RecalibrationComposedOnUncheckedRow(mark.mark);
        bool same_words = sentence.has_value();
        for (const auto& row : world.ticks.composed->first.rows)
            if (row.kind == "calibrationMark") same_words = same_words && row.text == *sentence;
        Check(same_words, label + ": the row of the mark is the shared sentence of an unchecked calibration");
    }
    const auto log = world.LogCopy();
    const std::string line = kDecidedLogPrefix + "composed_on_unchecked=1 mark_state=" + mark.word + " camera_operations=0";
    Check(std::count(log.begin(), log.end(), line) == (mark.unchecked_side ? 1 : 0),
        label + (mark.unchecked_side ? ": the log says it once, in the window's line" : ": the log does not say it"));
    std::size_t said = 0, not_recorded = 0, condition_lines = 0;
    for (const auto& entry : log) {
        if (entry.starts_with(kDecidedLogPrefix + "composed_on_unchecked=1")) ++said;
        if (entry == kDecidedLogPrefix + "composed_on_unchecked_record=0") ++not_recorded;
        if (entry == kDecidedLogPrefix + "condition_reread=0" || entry == kDecidedLogPrefix + "condition_revision_matches=0") ++condition_lines;
    }
    Check(said == (mark.unchecked_side ? 1U : 0U), label + ": no other mark is said in the log");
    Check(not_recorded == 0, label + ": the log does not say that the record could not be written");
    // Nothing was written, so the composite was made with the condition of the shot and no reading after a writing is spoken of.
    Check(condition_lines == 0, label + ": the log speaks of no condition read again after a writing");
}

// Quit and a drawing pair that only a deadline stopped, under each of the four marks: the mark is the one in force, and the composite says it
// exactly on the side of "unchecked". Neither writes to the settings.
void TestDeskComposedOnEachMark() {
    unsigned number = 1300;
    for (const auto& mark : kMarkCases) {
        for (const bool quit : {true, false}) {
            const std::string label = std::string(quit ? "quit" : "stopped drawing") + " on " + mark.word;
            DriveOptions options;
            options.first_mark = mark.mark;
            DriveWorld world(number, options);
            number += 2;
            Check(world.desk->MarkInForce() == mark.mark, label + ": the desk starts with the mark in force");
            if (quit) {
                Check(world.ToResult(), label + ": the result is reached");
                Check(world.PressDecide(RecalibrationDecision::quit), label + ": quit is taken");
            } else {
                Check(world.PressOpen() && world.PressShoot(RecalibrationShot::mat), label + ": the first shot is asked for");
                world.EndShot(WpdAgentCapturePurpose::calibration_mat);
                Check(world.PressShoot(RecalibrationShot::drawing), label + ": the second shot is asked for");
                auto shot = world.Shot(WpdAgentCapturePurpose::calibration_drawing);
                shot.end = WpdAgentCalibrationShotEnd::stopped_after_originals;
                shot.past_deadline = true;
                if (world.desk->ShotEnded(shot, world.facts)) ++world.ticks.resume_live;
                Check(world.desk->Phase() == RecalibrationPhase::composing, label + ": the pair is composed, not calculated");
            }
            Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends after the composite");
            Check(!world.ticks.condition_written && Snapshot(world.Settings()) == world.Initial(), label + ": nothing is written to the settings");
            const auto purpose = quit ? WpdAgentCapturePurpose::calibration_decided : WpdAgentCapturePurpose::calibration_drawing;
            Check(world.ticks.composed.has_value() && world.ticks.composed->second == purpose &&
                world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite, label + ": a composite is made, for the purpose of the flow's end");
            if (world.ticks.composed)
                CheckDeskCompositeRows(world.ticks.composed->first, quit ? RecalibrationQuitText() : RecalibrationNotCalibratedText(false),
                    mark.unchecked_side, label);
            CheckMarkOfFlowComposite(world, mark, label);
        }
    }
}

// A decision to use that cannot write (the sink of the confirmation cannot be made) while the calibration in force is unchecked: nothing is
// written, the composite of the drawing's pair is made with the condition of the shot, its row `calibration` says that the confirmation did not
// happen (the reason write-failed: the writing could not begin), and it carries the row of the unchecked calibration that is still in force.
void TestDeskConfirmationThatCannotBeWritten() {
    const MarkCase& unchecked = kMarkCases[0];
    const std::string label = "use unchecked that cannot be written, on unchecked";
    DriveOptions options;
    options.first_mark = unchecked.mark;
    options.confirm_sink_fails = true;
    DriveWorld world(1320, options);
    Check(world.ToResult(), label + ": the result is reached");
    Check(world.PressDecide(RecalibrationDecision::use_unchecked), label + ": use unchecked is taken");
    Check(world.Pump([&] { return world.desk->Phase() == RecalibrationPhase::idle; }, std::chrono::seconds(600)), label + ": the flow ends after the composite");
    Check(world.ConfirmSinksAsked() == 1, label + ": the sink of the confirmation was asked for once");
    Check(!world.ticks.condition_written && Snapshot(world.Settings()) == world.Initial(), label + ": nothing is written to the settings");
    Check(world.desk->MarkInForce() == unchecked.mark, label + ": the mark in force is still the unchecked one");
    const auto log = world.LogCopy();
    Check(std::count(log.begin(), log.end(), std::string("recalibration_confirmed=0 reason=write-failed")) == 1, label + ": the log says once why nothing was written");
    const auto sentence = RecalibrationNotConfirmedText("write-failed");
    Check(world.ticks.composed.has_value() && world.ticks.composed->second == WpdAgentCapturePurpose::calibration_decided &&
        world.ticks.composed->first.kind == WpdAgentV3ResultKind::Composite, label + ": the composite is made, for the purpose calibration_decided");
    if (world.ticks.composed) CheckDeskCompositeRows(world.ticks.composed->first, sentence, true, label);
    const auto idle = world.desk->StateOf(world.facts);
    Check(!idle.rows.empty() && idle.rows.front().text == sentence, label + ": the idle screen says the same sentence first");
    CheckMarkOfFlowComposite(world, unchecked, label);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 8. What the two screens judge alike
// ---------------------------------------------------------------------------------------------------------------------------------
// How a calibration shot ended is one judgement: the shared RecalibrationCaptureEndOf, which the development window calls on the facts that it reads
// from its pair (SaveRecalibrationPair), gives what the camera program's own end of a shot (EndCalibrationShot) gives for the same facts, in every
// combination of the shot (mat or drawing), the originals (verified or not), a stop, a hold and the camera side.
void TestShotEndIsJudgedAlike() {
    namespace capture = a0::phase0::experimental::wpd_agent_still_capture_detail;
    Sandbox sandbox;
    const auto run = MakeRun(sandbox, 1100);
    const auto id = rs::RunId::Check(run.Path().filename().string());
    Check(id.has_value(), "shot end: the run has an id");
    if (!id) return;
    using Side = WpdAgentV3CameraSide;
    unsigned compared = 0;
    for (const bool drawing : {false, true})
        for (const bool verified : {false, true})
            for (const bool stopped : {false, true})
                for (const bool hold : {false, true})
                    for (const auto side : {Side::NotSent, Side::Complete, Side::Deadline, Side::Failed, Side::Uncertain}) {
                        WpdAgentStillCaptureRequest request{*id, {"CAM-A", "CAM-B"}, std::string(64, '7'), WpdAgentStillClock::now(),
                            WpdAgentStillCaptureSetup{}, drawing ? WpdAgentCapturePurpose::calibration_drawing : WpdAgentCapturePurpose::calibration_mat};
                        VerifiedStillPair pair;
                        pair.published = verified;
                        pair.complete = side == Side::Complete;
                        for (auto& original : pair.originals) {
                            original.success = verified;
                            original.published = verified;
                            original.sha256 = verified ? std::string(64, 'c') : std::string{};
                            original.bytes = verified ? 100U : 0U;
                        }
                        WpdAgentStillCaptureControl control;
                        control.stop_requested.store(stopped);
                        WpdAgentStillCaptureCompletion completion;
                        completion.result.camera_side = side;
                        completion.result.record.past_deadline = side == Side::Deadline;
                        capture::EndCalibrationShot(request, run, pair, hold, control, completion);

                        RecalibrationShotEndFacts facts;
                        facts.drawing = drawing;
                        facts.originals_verified = verified;
                        facts.stopped = stopped;
                        facts.hold_up = hold;
                        facts.past_deadline = side == Side::Deadline;
                        facts.camera_complete = side == Side::Complete;
                        const auto shared = RecalibrationCaptureEndOf(facts);
                        const auto agent = completion.calibration ? wpd_agent_recalibration_desk_detail::FlowEndOf(completion.calibration->end) :
                            RecalibrationCaptureEnd::failed;
                        Check(completion.calibration.has_value() && shared == agent,
                            std::string("shot end: the same end for drawing=") + (drawing ? "1" : "0") + " verified=" + (verified ? "1" : "0") +
                                " stopped=" + (stopped ? "1" : "0") + " hold=" + (hold ? "1" : "0") + " side=" + std::to_string(static_cast<int>(side)));
                        ++compared;
                    }
    // The shot (2) x the originals (2) x the stop (2) x the hold (2) x the camera side (5) of the loops above.
    Check(compared == 2U * 2U * 2U * 2U * 5U, "shot end: every combination was compared");
    // The three ends that the design names, by their facts.
    Check(RecalibrationCaptureEndOf({true, true, false, false, false, true}) == RecalibrationCaptureEnd::complete, "shot end: a whole drawing pair is calibrated from");
    Check(RecalibrationCaptureEndOf({true, true, false, false, true, false}) == RecalibrationCaptureEnd::stopped_after_originals,
        "shot end: a drawing pair that the deadline stopped is composed");
    Check(RecalibrationCaptureEndOf({true, true, false, true, false, true}) == RecalibrationCaptureEnd::stopped_after_originals,
        "shot end: a drawing pair that a hold stopped is composed");
    Check(RecalibrationCaptureEndOf({false, true, false, false, true, false}) == RecalibrationCaptureEnd::failed,
        "shot end: a pair on the mat that the deadline stopped is not composed");
}

// ---------------------------------------------------------------------------------------------------------------------------------
// #468: a placement that the condition cannot draw (layout_uncovered) lets the calibration's two shots in
// ---------------------------------------------------------------------------------------------------------------------------------
// The condition on disk (N) is named by the flow even though nothing draws it: the flow's facts, the rows of the way in, the pair of shots, the
// setup of a capture made from a frozen view of such a placement and the end of a calibration shot all carry N's hash, and a placement that the
// condition draws is not changed by any of this. The session's own reader (RecalibrationFacts of wpd_camera_agent_v3_session.hpp) is not reached
// from here (no scene runs the stage 2 session with the desk): that else branch is held by reading only.
void TestUncoveredPlacementShots() {
    namespace capture = a0::phase0::experimental::wpd_agent_still_capture_detail;
    namespace product = a0::phase0::experimental::wpd_agent_product_still_detail;
    // 1. The flow's facts: the hash of N when only an uncovered placement stands, the drawn condition's own otherwise, none when neither.
    {
        WpdAgentRecalibrationSessionFacts uncovered;
        uncovered.stage3.live_running = true;
        uncovered.stage3.composite_ready = true;
        uncovered.uncovered_condition_sha256 = "X";
        const auto facts = over::FlowFactsOf(uncovered, true);
        Check(facts.condition_available && facts.condition_sha256 == "X", "uncovered: the flow names the condition on disk");
        WpdAgentRecalibrationSessionFacts drawn = uncovered;
        drawn.uncovered_condition_sha256.clear();
        drawn.condition_sha256 = "Y";
        const auto as_before = over::FlowFactsOf(drawn, true);
        Check(as_before.condition_available && as_before.condition_sha256 == "Y", "a drawn condition: the flow names it, as before");
        WpdAgentRecalibrationSessionFacts neither = drawn;
        neither.condition_sha256.clear();
        const auto none = over::FlowFactsOf(neither, true);
        Check(!none.condition_available && none.condition_sha256.empty(), "no condition: none is named, as before");
        drawn.uncovered_condition_sha256 = "X";
        Check(over::FlowFactsOf(drawn, true).condition_sha256 == "Y", "a drawn condition wins over the uncovered one");
    }
    // 2. The desk: the rows of the way in are the sample's three and one sentence more (no warning of a missing condition), the way in is open,
    // the mat is shot, the pair is kept for the drawing and the drawing's shot is not refused as a changed condition.
    {
        DeskRig plain;
        const auto sample = plain.desk->StateOf(plain.facts).entry_rows;
        DeskRig rig;
        rig.facts.placement_uncovered = true;
        rig.facts.sequence_in_force.reset();
        const auto rows = rig.desk->StateOf(rig.facts).entry_rows;
        Check(rows.size() == sample.size() + 1, "uncovered: one row more than the sample's rows of the way in");
        bool same_before = rows.size() >= sample.size();
        for (std::size_t i = 0; same_before && i < sample.size(); ++i) same_before = rows[i].kind == sample[i].kind && rows[i].text == sample[i].text;
        Check(same_before, "uncovered: the sample's rows come first, unchanged");
        if (!rows.empty()) {
            Check(rows.back().kind == RecalibrationRowKindCode(RecalibrationRowKind::text) && rows.back().text == RecalibrationEntryUncoveredText() &&
                    rows.back().text == rig_layout_text::kEntryPlacementUncoveredDraft,
                "uncovered: the last row is the sentence of the uncovered placement");
        }
        Check(std::ranges::count_if(rows, [](const WpdAgentV3Row& row) { return row.kind == RecalibrationRowKindCode(RecalibrationRowKind::warning); }) == 0,
            "uncovered: no warning row (the condition is there)");
        Check(rig.Open() && rig.Shoot(RecalibrationShot::mat), "uncovered: the way in and the mat shot are not refused");
        Check(rig.EndMatShot() && rig.desk->Phase() == RecalibrationPhase::awaiting_drawing, "uncovered: the mat shot that ends whole waits for the drawing");
        const auto step = rig.desk->Judge(RecalibrationFlowEvent::Shoot(RecalibrationShot::drawing, rig.Serial()), rig.facts);
        Check(step.accepted && step.refusal == RecalibrationRefusal::none, "uncovered: the drawing's shot is taken (the pair belongs to one condition)");
        // The same desk without the uncovered placement keeps its three rows: the way in of a placement that the condition draws is not changed.
        Check(plain.desk->StateOf(plain.facts).entry_rows.size() == sample.size(), "a placement that the condition draws: the rows are the sample's");
    }
    // 3. The setup of a capture from a frozen view of that placement.
    {
        AgentCondition uncovered;
        uncovered.code = AgentConditionCode::layout_uncovered;
        uncovered.sha256 = "X";
        const auto setup = product::CaptureSetupFromFrozenView(uncovered, nullptr, std::nullopt);
        Check(setup.placement_uncovered && setup.uncovered_condition_sha256 == "X" && !setup.selection.loaded.has_value(),
            "uncovered: the capture's setup names the condition on disk and carries no condition to draw");
        AgentCondition other;
        other.code = AgentConditionCode::read;
        other.sha256 = "Z";
        const auto plain = product::CaptureSetupFromFrozenView(other, nullptr, std::nullopt);
        Check(!plain.placement_uncovered && plain.uncovered_condition_sha256.empty(), "any other condition: the new field stays empty");
    }
    // 4. The end of a calibration shot in that placement carries the hash of the condition on disk.
    {
        Sandbox sandbox;
        const auto run = MakeRun(sandbox, 1101);
        const auto id = rs::RunId::Check(run.Path().filename().string());
        Check(id.has_value(), "uncovered shot end: the run has an id");
        if (!id) return;
        for (const bool uncovered : {true, false}) {
            WpdAgentStillCaptureSetup setup;
            setup.placement_uncovered = uncovered;
            if (uncovered) setup.uncovered_condition_sha256 = std::string(64, 'e');
            WpdAgentStillCaptureRequest request{*id, {"CAM-A", "CAM-B"}, std::string(64, '7'), WpdAgentStillClock::now(), setup,
                WpdAgentCapturePurpose::calibration_mat};
            VerifiedStillPair pair;
            pair.published = true;
            pair.complete = true;
            for (auto& original : pair.originals) {
                original.success = true;
                original.published = true;
                original.sha256 = std::string(64, 'c');
                original.bytes = 100U;
            }
            WpdAgentStillCaptureControl control;
            WpdAgentStillCaptureCompletion completion;
            completion.result.camera_side = WpdAgentV3CameraSide::Complete;
            capture::EndCalibrationShot(request, run, pair, false, control, completion);
            Check(completion.calibration.has_value(), "uncovered shot end: the shot has its end");
            if (completion.calibration)
                Check(completion.calibration->condition_sha256 == (uncovered ? std::string(64, 'e') : std::string{}),
                    uncovered ? "uncovered shot end: the shot names the condition on disk" : "a placement without a condition to draw and none uncovered: no hash");
        }
    }
}

// The wrapper WithComposedOnUncheckedMark (what the session wraps the pair capture's job with), given a stand-in job that hands its completion a
// run: the wrapper gives the row, the record and the log line that the development window's pair capture gives (SavePairReview: the shared
// sentence of RecalibrationComposedOnUncheckedRow, the state ComposedOnUncheckedCalibration with the state's code in the capture's record, and the
// line "pair_composed_on_unchecked=1 mark_state=<code>"), with the same judgement: a composite was made and the mark is on the side of
// "unchecked". Every other result, and every other mark, is left as it was. This holds the wrapper only: the job here hands the run itself, so it
// says nothing of whether the real pair capture hands its run to the completion (agent_stage4_live_agreement_tests.cpp holds that).
void TestPairCaptureMarkIsTheWindows() {
    Sandbox sandbox;
    unsigned number = 1200;
    for (const auto state : {RecalibrationMarkState::checked, RecalibrationMarkState::unchecked, RecalibrationMarkState::line_not_met,
             RecalibrationMarkState::unknown, RecalibrationMarkState::not_calibrated})
        for (const bool composite : {true, false}) {
            const auto run = MakeRun(sandbox, number++);
            const std::string code(RecalibrationMarkStateCode(state));
            const std::string label = std::string("pair capture mark ") + code + (composite ? " composite" : " originals only");
            std::vector<std::string> log;
            unsigned finished = 0;
            WpdAgentStillCaptureJob job;
            job.run = [&run, composite](CameraHoldSession&, WpdAgentStillCaptureControl&) {
                WpdAgentStillCaptureCompletion completion;
                completion.run = run;
                completion.result.run_id = run.Path().filename().string();
                completion.result.kind = composite ? WpdAgentV3ResultKind::Composite : WpdAgentV3ResultKind::OriginalsOnly;
                completion.result.rows.push_back({"result", "made"});
                return completion;
            };
            job.finish = [&finished](const WpdAgentStillCaptureCompletion&) { ++finished; };
            const auto marked = over::WithComposedOnUncheckedMark(std::move(job), state, [&log](std::string_view line) { log.emplace_back(line); });
            CameraHoldSession holds;
            WpdAgentStillCaptureControl control;
            const auto completion = marked.run(holds, control);
            marked.finish(completion);

            const bool expected = composite && RecalibrationMarkIsUnchecked(state);
            const auto sentence = RecalibrationComposedOnUncheckedRow(state);
            std::size_t mark_rows = 0;
            bool same_words = true;
            for (const auto& row : completion.result.rows) {
                if (row.kind != "calibrationMark") continue;
                ++mark_rows;
                same_words = same_words && sentence && row.text == *sentence;
            }
            Check(finished == 1, label + ": the capture's own finish runs once");
            Check(mark_rows == (expected ? 1U : 0U) && same_words, label + ": the row of the mark, in the window's sentence, only for a composite on an unchecked calibration");
            Check(completion.result.rows.front().kind == "result", label + ": the rows of the composite stay first");
            const auto record = run.Path() / "state" / "composed-on-unchecked-calibration.json";
            Check(Exists(record) == expected, label + ": the record is in the capture's run only for a composite on an unchecked calibration");
            if (expected) {
                const auto text = ReadAll(record);
                Check(text.find("\"state\":\"ComposedOnUncheckedCalibration\"") != std::string::npos && text.find("\"errorDetail\":\"" + code + "\"") != std::string::npos,
                    label + ": the record holds the window's state and the state's code");
            }
            const auto lines = std::count(log.begin(), log.end(), "pair_composed_on_unchecked=1 mark_state=" + code);
            Check(lines == (expected ? 1 : 0) && log.size() == static_cast<std::size_t>(lines), label + ": the window's log line, once, and nothing else");
        }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// 7. The place of the settings: the agent writes where the two screens read (paths only; no real folder is looked at)
// ---------------------------------------------------------------------------------------------------------------------------------
// WpdAppDataFolder, WpdPhase0Folder and AgentSettingsFolder work a path out from the known folder and touch no file. The store's root
// check (the stat of a folder) runs on the temporary folder of the sandbox only. The source check (settings_root_source_tests.cmake) holds that
// the store's known folder is WpdAppDataFolder() and that the folders of both screens are WpdPhase0Folder(); this test holds the paths.
void TestSettingsPlaceAgrees() {
    const fs::path app_data = WpdAppDataFolder();
    const fs::path phase0 = WpdPhase0Folder();
    Check(phase0.parent_path() == app_data && phase0.filename() == L"phase0", "the folder of the settings is phase0 under the application data folder");
    Check(AgentSettingsFolder() == phase0, "the folder that the agent's live session reads is that folder");
    Check(AgentIdentityMapPath().parent_path() == phase0, "the identity map is in that folder as well");

    Sandbox sandbox;
    const auto records = rs::TrustedRecordRoot::ForKnownFolder();
    const auto settings = rs::TrustedSettingsRoot::ForSameKnownFolder(records);
    // The same formula on the real application data folder, in text: the records root is <app data>\operator-wpd, the settings root is the
    // sibling phase0. With the store's known folder being the sandbox (the test's answer), the formula gives the sandbox's phase0; with the
    // real one it gives WpdPhase0Folder(), which is what the two screens read.
    Check(records.Path() == sandbox.Base() / "operator-wpd", "the records root is operator-wpd under the known folder");
    Check(settings.Path() == sandbox.Base() / "phase0", "the settings root the agent writes is phase0 beside it");
    Check(settings.Path().filename() == phase0.filename() && records.Path().filename() == L"operator-wpd", "the two names are the ones that the real places are made with");
    Check((app_data / records.Path().filename()).parent_path() / settings.Path().filename() == phase0, "the same formula on the real known folder is the folder that both screens read");
    Check(settings.Path() != records.Path() && !Throws([&] { (void)rs::TrustedSettingsRoot::ForSameKnownFolder(records); }), "the roots are two places");
}

// The two SHA-256 functions of the program (the one of the records, the one of the condition writer) give the same text for the same bytes.
void TestShaImplementationsAgree() {
    std::vector<std::vector<unsigned char>> inputs{{}, {0}, {'a', 'b', 'c'}};
    std::vector<unsigned char> longer(1000);
    for (std::size_t i = 0; i < longer.size(); ++i) longer[i] = static_cast<unsigned char>((i * 131 + 17) & 0xff);
    inputs.push_back(longer);
    inputs.emplace_back(55, 'x');
    inputs.emplace_back(56, 'x');
    inputs.emplace_back(64, 'x');
    for (const auto& bytes : inputs)
        Check(a0::phase0::Sha256Hex(bytes) == m2e::FixedCompositeBytesSha256(bytes), "the two SHA-256 functions agree on " + std::to_string(bytes.size()) + " bytes");
    Check(a0::phase0::Sha256Hex({'a', 'b', 'c'}) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "and both are SHA-256");
}

// What the entrance takes and what the readers take are one limit.
void TestEntranceLimitsAgreeWithReaders() {
    Sandbox sandbox;
    const auto records = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(records);
    fs::create_directories(sandbox.Settings() / std::string(m2e::kFixedCompositeRevisionFolderName));
    const auto settings = rs::TrustedSettingsRoot::ForSameKnownFolder(records);
    const auto fill = [](std::size_t size) { return std::vector<unsigned char>(size, ' '); };
    const auto number = [](std::uint32_t n) { return *rs::RevisionNumber::Check(n); };
    // The entrance writes a revision only after the one before it, and never the first (it is there before the agent writes anything): the revision
    // before the one that is placed here is put by hand, as the first revision is in a settings folder.
    PlaceFile(sandbox.Settings() / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(10), "{}");
    Check(Throws([&] { (void)rs::PublishRevisionExclusive(settings, number(1), fill(m2e::kMaximumFixedCompositeConditionV3Bytes)); }), "the first revision is not placed by the entrance, whatever its size");
    Check(!Throws([&] { (void)rs::PublishRevisionExclusive(settings, number(11), fill(m2e::kMaximumFixedCompositeConditionV3Bytes)); }), "a revision as large as the reader takes is placed");
    Check(Throws([&] { (void)rs::PublishRevisionExclusive(settings, number(12), fill(m2e::kMaximumFixedCompositeConditionV3Bytes + 1)); }), "one byte more is refused: the reader would not read it");
    Check(!Exists(sandbox.Settings() / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(1)) &&
        !Exists(sandbox.Settings() / std::string(m2e::kFixedCompositeRevisionFolderName) / m2e::FixedCompositeRevisionFileName(12)), "neither refused revision left a file");
    Check(!Throws([&] { (void)rs::PublishProfileCopyExclusive(settings, std::vector<unsigned char>(m2e::kMaximumFixedCompositeProfileBytes, 'p')); }), "a profile as large as the reader takes is placed");
    Check(Throws([&] { (void)rs::PublishProfileCopyExclusive(settings, std::vector<unsigned char>(m2e::kMaximumFixedCompositeProfileBytes + 1, 'q')); }), "one byte more is refused");
    const auto profile = *rs::ProfileSha256::Check(std::string(64, 'a'));
    Check(!Throws([&] { (void)rs::PublishRecalibrationMarkExclusive(settings, profile, fill(kMaximumRecalibrationMarkBytes)); }), "a mark as large as the reader takes is placed");
    const auto other = *rs::ProfileSha256::Check(std::string(64, 'b'));
    Check(Throws([&] { (void)rs::PublishRecalibrationMarkExclusive(settings, other, fill(kMaximumRecalibrationMarkBytes + 1)); }), "one byte more is refused");
}

// #471: the keep of a position set by hand, as the product's boundary runs it (KeepHandRevision): it reads the revision in force and its
// profile from the settings folder, makes the next revision with the pose as its base pose and places it through the one write of a
// revision. What it refuses writes nothing; what it places is read by the reader of the Agent's capture and of the window.
void TestKeepHandRevision() {
    namespace product = a0::phase0::experimental::wpd_agent_product_recalibration_detail;
    using End = WpdAgentHandKeepEnd;
    Sandbox sandbox;
    const auto records = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(records);
    const auto folder = MakeSettingsIn(sandbox.Settings(), false);
    const auto settings = rs::TrustedSettingsRoot::ForSameKnownFolder(records);
    const auto parent = Active(folder);
    Check(parent.has_value(), "keep: the settings folder has its first revision");
    if (!parent) return;
    const auto now = std::chrono::system_clock::now();
    const auto request_of = [&](const std::string& condition, double tx_mm, double rz_deg) {
        WpdAgentHandKeepRequest request;
        request.condition_sha256 = condition;
        request.pose = parent->condition.base_pose;
        request.pose.tx_mm += tx_mm;
        request.pose.rz_deg += rz_deg;
        request.threads = 2;
        return request;
    };
    const auto before = Snapshot(folder);

    // What is refused writes nothing.
    auto out = product::KeepHandRevision(settings, ps::Hash(), request_of(parent->file_sha256, 0, 0), now);
    Check(out.end == End::nothing_to_keep && !out.may_be_written, "keep: the pose of the revision in force is nothing to keep");
    out = product::KeepHandRevision(settings, ps::Hash(), request_of(std::string(64, 'e'), 0.25, 0), now);
    Check(out.end == End::condition_changed && !out.may_be_written, "keep: a result of another revision than the one in force is refused");
    out = product::KeepHandRevision(settings, ps::Hash(), request_of(std::string(), 0.25, 0), now);
    Check(out.end == End::condition_changed && !out.may_be_written, "keep: a result that names no revision is refused");
    out = product::KeepHandRevision(settings, ps::Hash(), request_of(parent->file_sha256, 100, 0), now);   // the pose range of these settings is 5 mm
    Check(out.end == End::outside_range && !out.may_be_written, "keep: a pose outside the pose range is refused");
    Check(Snapshot(folder) == before, "keep: nothing that was refused changed the settings folder");

    // A small move is placed as revision 2.
    const auto moved = request_of(parent->file_sha256, 0.25, 0.05);
    out = product::KeepHandRevision(settings, ps::Hash(), moved, now);
    Check(out.end == End::kept && out.sequence == 2U && out.may_be_written && !out.revision_sha256.empty(), "keep: a small move is placed as the next revision");
    if (out.end != End::kept) return;
    const auto kept = ReadConditionV3InForce(folder, ps::Hash());
    Check(kept.has_value() && kept->file_sha256 == out.revision_sha256 && kept->condition.revision.sequence == 2U,
        "keep: the reader of the capture and of the window reads the revision that was placed");
    if (!kept) return;
    const auto& made = kept->condition;
    Check(made.revision.change.kind == m2e::FixedCompositeRevisionKind::manual_adjustment && made.revision.parent_sha256 == parent->file_sha256,
        "keep: it is a hand adjustment of the revision that was in force");
    Check(made.base_pose.tx_mm == moved.pose.tx_mm && made.base_pose.ty_mm == moved.pose.ty_mm && made.base_pose.rz_deg == moved.pose.rz_deg &&
        made.base_pose.rx_deg == moved.pose.rx_deg && made.base_pose.ry_deg == moved.pose.ry_deg && made.base_pose.tz_percent == moved.pose.tz_percent,
        "keep: the base pose read back is the pose that was kept, value for value");
    Check(made.source.profile_file_sha256 == parent->condition.source.profile_file_sha256 && made.placement == parent->condition.placement,
        "keep: the profile and the placement are the parent's");
    Check(out.rotation_deg == moved.pose.rz_deg - parent->condition.base_pose.rz_deg && std::hypot(out.seam_dx_px, out.seam_dy_px) > 0.0,
        "keep: the outcome says what was entered");
    {
        auto after = Snapshot(folder);
        const auto name = std::string(m2e::kFixedCompositeRevisionFolderName) + "/" + m2e::FixedCompositeRevisionFileName(2);
        Check(after.erase(name) == 1U && after == before, "keep: the one file that was added is the revision; nothing else changed");
    }

    // The result that was kept goes on from the revision that was placed; the one before is no longer in force.
    out = product::KeepHandRevision(settings, ps::Hash(), request_of(parent->file_sha256, 0.5, 0), now);
    Check(out.end == End::condition_changed && !out.may_be_written, "keep: the revision before is no longer the one in force");
    const auto second = request_of(kept->file_sha256, 0.5, 0.05);
    out = product::KeepHandRevision(settings, ps::Hash(), second, now);
    Check(out.end == End::kept && out.sequence == 3U, "keep: a further move is placed on the revision that was kept");
    const auto third = Active(folder);
    Check(third.has_value() && third->condition.revision.sequence == 3U && third->condition.revision.parent_sha256 == kept->file_sha256 &&
        third->condition.base_pose.tx_mm == second.pose.tx_mm, "keep: revision 3 follows revision 2");
    if (!third) return;

    // A position with a paper surface (an estimate fitted the paper's height): a record has no surface, so what is placed is the pose that
    // draws the same at the seam on the table plane, not the pose that was given. A level paper leaves next to nothing along the seam.
    auto raised = request_of(third->file_sha256, 0.75, 0.05);
    raised.surface.h0_mm = 3.0;
    out = product::KeepHandRevision(settings, ps::Hash(), raised, now);
    Check(out.end == End::kept && out.sequence == 4U, "keep: a position with a paper surface is placed as the next revision");
    const auto fourth = Active(folder);
    Check(fourth.has_value() && fourth->condition.revision.sequence == 4U, "keep: revision 4 is in force");
    if (!fourth) return;
    {
        namespace cr = m2e::content_registration;
        const auto& parameters = fourth->profile.parameters;
        const cr::PoseModel model(parameters.camera_b);
        const auto centre_a = cr::PoseModel(parameters.camera_a).Centre({});
        const auto origin = cr::SurfaceOriginMm(parameters.raster, fourth->condition.seam.column);
        const auto frame = cr::FrameOfRaster(parameters.raster);
        const m2e::RegisteredMapping seen{raised.pose, raised.surface, std::nullopt};
        const m2e::RegisteredMapping placed{fourth->condition.base_pose, {}, std::nullopt};
        const m2e::RegisteredMapping pose_alone{raised.pose, {}, std::nullopt};
        const auto difference = [&](const m2e::RegisteredMapping& other) {
            return m2e::SeamDifferencePx(model, centre_a, origin, frame, seen, other, fourth->condition.seam.column, parameters.raster.height_pixels);
        };
        const double kept_difference = difference(placed), dropped_difference = difference(pose_alone);
        Check(kept_difference < 0.5, "keep: the revision in force draws what was seen along the seam (" + std::to_string(kept_difference) + " px)");
        Check(dropped_difference > 4.0 * kept_difference && dropped_difference > 0.5,
            "keep: the pose alone would not have been the position that was seen (" + std::to_string(dropped_difference) + " px)");
        Check(out.seen_difference_px == kept_difference, "keep: the outcome says how far the kept position is from the one that was seen");
        Check(fourth->condition.base_pose.rz_deg == raised.pose.rz_deg && fourth->condition.base_pose.rx_deg == raised.pose.rx_deg &&
            fourth->condition.base_pose.ry_deg == raised.pose.ry_deg && fourth->condition.base_pose.tz_percent == raised.pose.tz_percent,
            "keep: the rotation, the tilt and the height of the pose are the ones given");
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
int Run(const std::string& name, void (*test)()) {
    try {
        test();
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << '\n';
    }
    return 0;
}

}  // namespace

// Defined in agent_recalibration_rows_tests.cpp (the second source of this program).
void RunRecalibrationRowsScenes();

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "usage: a0_agent_stage4_recalibration_tests <repository root> <rig profile v2 fixture folder> [summary folder]\n";
        return 2;
    }
    repository_root = argv[1];
    rig_fixture = ReadAll(fs::path(argv[2]) / "calibrated-draft.json");
    if (rig_fixture.empty()) {
        std::cerr << "the rig profile fixture is missing\n";
        return 2;
    }
    if (argc >= 4) summary_folder = argv[3];
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) {
        std::cerr << "COM could not be started\n";
        return 2;
    }

    Run("TestTables", TestTables);
    Run("TestDeskSentencesAgainstSamples", TestDeskSentencesAgainstSamples);
    Run("TestEntryRowsAgainstSamples", TestEntryRowsAgainstSamples);
    Run("TestEntryRowsOfTurnsThatDiffer", TestEntryRowsOfTurnsThatDiffer);
    Run("TestWarningRowsOfAShotThatDidNotFail", TestWarningRowsOfAShotThatDidNotFail);
    Run("TestComposedOnUncheckedRowIsShared", TestComposedOnUncheckedRowIsShared);
    Run("TestDecidedPairPositionAndRevisionLine", TestDecidedPairPositionAndRevisionLine);
    Run("TestShotEndIsJudgedAlike", TestShotEndIsJudgedAlike);
    Run("TestUncoveredPlacementShots", TestUncoveredPlacementShots);
    Run("TestPairCaptureMarkIsTheWindows", TestPairCaptureMarkIsTheWindows);
    Run("TestSettingsPlaceAgrees", TestSettingsPlaceAgrees);
    Run("TestShaImplementationsAgree", TestShaImplementationsAgree);
    Run("TestEntranceLimitsAgreeWithReaders", TestEntranceLimitsAgreeWithReaders);
    Run("TestKeepHandRevision", TestKeepHandRevision);
    Run("RunRecalibrationRowsScenes", RunRecalibrationRowsScenes);
    std::vector<std::string> summary;
    std::vector<RecalibrationJobOutcome> outcomes;
    try {
        TestJobThroughBothSinks(summary, outcomes);
        TestConfirmThroughBothSinks(outcomes, summary);
        const RecalibrationJobOutcome* unchecked = PickUnchecked(outcomes);
        Check(unchecked != nullptr, "an unchecked outcome for the scenes of the mark");
        if (unchecked) TestMarkReader(*unchecked);
        if (unchecked) TestFirstNewFormatRevisionNotice(*unchecked);
        TestDeskUse(summary);
        TestDeskQuit(summary);
        TestDeskDecidedAtAHandPosition(summary);
        TestDeskDecidedAtTheConditionsOwnPosition(summary);
        TestDeskWrittenConditionIsReadBack(summary);
        TestDeskDecidedAfterTheConditionMoved(summary);
        TestDeskDecidedWithARefusedCondition(summary);
        TestDeskDecidedWithAnUnreadableCondition(summary);
        TestDeskRetake();
        TestDeskAbort();
        TestDeskJobNotStarted();
        TestDeskStoppedDrawing(summary);
        TestDeskComposedOnEachMark();
        TestDeskConfirmationThatCannotBeWritten();
    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "FAIL: a scene stopped with an exception: " << error.what() << '\n';
    }
    if (!summary_folder.empty()) {
        std::error_code ignored;
        fs::create_directories(summary_folder, ignored);
        std::ofstream out(summary_folder / "agent-recalibration-summary.txt", std::ios::binary | std::ios::trunc);
        for (const auto& line : summary) out << line << '\n';
    }
    std::cout << "agent stage 4 recalibration: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    CoUninitialize();
    return failures == 0 ? 0 : 1;
}
