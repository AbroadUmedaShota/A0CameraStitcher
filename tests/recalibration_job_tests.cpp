// The job and the confirmation of the recalibration of camera B from one pair (#434 lane B; recalibration_job.hpp, recalibration_cli.hpp).
//
// The computation (the wide search, the six-degree estimate and the check on the new profile; about a minute on a real pair) is replaced by a
// stand-in that returns at once, so the rest runs in seconds: reading the condition, decoding the originals, the sample composite with the
// candidate as the selection, the classification of what was found (checked / not checked / found not to fit), the record in the staging
// folder, and the confirmation that writes into the settings folder. The frames are flat JPEGs of the full sensor size: a flat sheet cannot be
// measured, so the sample comes back "not checked" and the unchecked path (a warning, an acknowledgement) is the one that runs here.
//
// Argument 1 is the shared rig profile v2 fixture folder, 2 the StillReview executable, 3 `on` when StillReview was built with
// A0_BUILD_WPD_RECALIBRATION and `off` otherwise. Argument 4 `full` (not run by ctest) adds a whole run with the real computation on a rendered
// pair in which both cameras were moved (A and B by different amounts). The settings folders are temporary copies.
// Every range, line and tolerance below is a value of this test; the rig and the paper are synthetic.
// The header of the job core comes first: it must stand on its own (the camera program reads it without the window header).
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
#include "a0/phase0/experimental/recalibration_mark_reader.hpp"
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/fixed_composite_tool_v3.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/recalibration_cli.hpp"
#include "a0/phase0/experimental/recalibration_job.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace a0::phase0::experimental;
namespace m2e = a0::m2::experimental;
namespace rc = a0::m2::experimental::recalibration;
namespace cr = a0::m2::experimental::content_registration;
namespace gate = a0::m2::experimental::registration_gate;
namespace render = a0::m2::render;
namespace ps = a0::phase0::experimental::pair_synthetic;
namespace fs = std::filesystem;
namespace json = a0::common::protocol_json;
using a0::m2::RigProfileV2;

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char* what, int line) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAILED (line " << line << "): " << what << '\n'; }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
bool HasLine(const std::vector<std::string>& lines, const std::string& part) {
    for (const auto& l : lines) if (Has(l, part)) return true;
    return false;
}
double Since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); }

const auto kNow = std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2000} / 1 / 1} + std::chrono::hours(12)};
const m2e::FixedCompositeSha256 kHash = ps::Hash();
constexpr const char* kMeasuredAt = "2000-01-01T00:00:00Z";

std::string ReadAll(const fs::path& path) { std::ifstream in(path, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
std::string HashOf(const std::string& text) { return kHash(std::vector<unsigned char>(text.begin(), text.end())); }

// Every file of a folder, by relative name, with its bytes: two snapshots are equal when nothing was added, removed or changed.
std::map<std::string, std::string> Snapshot(const fs::path& folder) {
    std::map<std::string, std::string> files;
    if (!fs::exists(folder)) return files;
    for (const auto& entry : fs::recursive_directory_iterator(folder))
        if (entry.is_regular_file()) files[fs::relative(entry.path(), folder).generic_string()] = ReadAll(entry.path());
    return files;
}
// Every entry of a folder, folders included (Snapshot holds only the files): two listings are equal when nothing was added or removed.
std::vector<std::string> Listing(const fs::path& folder) {
    std::vector<std::string> names;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) names.push_back(fs::relative(entry.path(), folder).generic_string());
    std::sort(names.begin(), names.end());
    return names;
}
fs::path root;
fs::path NewFolder(const std::string& name) {
    const auto path = root / name;
    fs::create_directories(path);
    return path;
}
void CopyFolder(const fs::path& from, const fs::path& to) { fs::copy(from, to, fs::copy_options::recursive); }

struct JsonFailure { [[noreturn]] static void Fail(std::string_view code, std::string_view) { throw std::invalid_argument("test json " + std::string(code)); } };
json::JsonValue Tree(const std::string& text) { return json::BasicJsonParser<JsonFailure>(text).Parse(); }
const json::JsonValue& At(const json::JsonValue& v, const char* key) { return v.object.at(key); }

// ---- The rig and the settings (the shared fixture, as in the recalibration test of the computation) ----
std::string fixture;
std::string RigText() {
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(fixture, 0, {10, 0, 100, 0, 10, 100}), 1, {10, 0, -5660, 0, 10, 100});
}
// 180 mm x 160 mm at 254 DPI: 1800 x 1600 pixels, the synthetic rig's seam column 900 (X = 650 mm).
render::OutputRaster Raster() { return ps::Raster(560000, 100000, 740000, 260000, 254); }
void TestRanges(m2e::FixedCompositeConditionV3& c) {
    c.registration.envelope = {5, 1, 0.5, 2};
    c.registration.surface_envelope = m2e::SurfaceEnvelope{10, 2};
    c.registration.limits.convergence_px = 0.05;
    c.registration.limits.minimum_unique_blocks = 2;
}
// A settings folder with the profile and revision r000001 (this test's ranges).
fs::path MakeSettings(const std::string& name, double convergence_px = 0) {
    const auto folder = NewFolder(name);
    auto c = ps::SampleCondition(folder, RigText(), m2e::MountOrientation::normal, Raster());
    TestRanges(c);
    if (convergence_px > 0) c.registration.limits.convergence_px = convergence_px;
    m2e::ValidateFixedCompositeConditionV3(c);
    const auto revisions = folder / std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2e::WriteFixedCompositeConditionV3(revisions, c);
    return folder;
}
std::optional<m2e::LoadedFixedCompositeConditionV3> Active(const fs::path& settings) {
    return m2e::LoadActiveFixedCompositeRevisionV3(settings / std::string(m2e::kFixedCompositeRevisionFolderName), kHash);
}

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
        a = b; b = c;
    }
    return cr::PoseParameters{0, 0, 0, b, 0, 0};
}

// The counts of an estimate whose fine stage stopped for want of points (too-few-points) on its first measurement, with nothing counted by
// the coarse stage and no vote (R = 0): the counts on which that reason alone is a lack of marks.
cr::EvidenceCounts StoppedFirstNothingCounted() {
    cr::EvidenceCounts e;
    e.rival_anchor_support = 0;
    e.outer_iterations = 1;
    return e;
}
constexpr std::uint32_t kNotCarried = std::numeric_limits<std::uint32_t>::max();   // the value EvidenceCounts starts a count with

// ---- The stand-in for the computation ----
enum class Fake { ready, check_not_trusted, check_doubtful, check_failed, check_out_of_range, displacement, no_overlap, band_uncovered, range_collapsed, tilt, throws, throws_memory, outside_sheet };
constexpr const char* kRecord = "{\"schema\":\"test-record\"}";
RecalibrationComputation FakeComputation(Fake mode, std::vector<std::string>* stages = nullptr) {
    RecalibrationComputation c;
    c.propose = [mode, stages](const rc::Inputs& in) {
        // The stand-in announces the stages the real computation announces; ProposeFromPose announces bake and check itself.
        if (in.progress) for (const auto s : {rc::Stage::wide_search, rc::Stage::fine_fit}) in.progress(s);
        if (stages) stages->push_back("propose");
        if (mode == Fake::throws) throw std::runtime_error("a failure inside the computation (C:\\secret\\path\\x.jpg)");
        if (mode == Fake::throws_memory) throw std::bad_alloc();
        const auto parent = RigProfileV2::Parse(in.profile_bytes).ValidateCalibrationForEvaluation(in.active.raster, render::Resampling::bilinear);
        // outside_sheet: B far enough along the sheet that the new raster would leave the profile's sheet. The real pieces hold the range inside
        // the sheet (#468) and then refuse it, because no band of overlap is left on it.
        const auto pose = PoseForShift(parent.camera_b, mode == Fake::outside_sheet ? 500.0 : 30.0);
        const rc::ProfileFit fit{0.1, 0.3, 50};
        rc::Proposal p;
        if (mode == Fake::no_overlap) {
            // The wide search found no overlap: it ran, and gave its reason.
            p.refusals = {rc::Refusal::no_overlap};
            p.refusal_reason[rc::Refusal::no_overlap] = "insufficient-tiles";
            p.wide_performed = true;
            p.wide.determined = false;
            p.wide.reason = "insufficient-tiles";
            p.detail = "wide search: insufficient-tiles";
            return p;
        }
        if (mode == Fake::band_uncovered || mode == Fake::range_collapsed) {
            // The wide search found B (the numbers are this test's), and the raster that follows B's cover could not be made. What the
            // computation had filled by then: the raster before, the place that the wide search saw, and the rows that are missing.
            const auto& r = in.active.raster;
            p.wide_performed = true;
            p.wide.determined = true;
            p.wide.tiles_agreed = 21; p.wide.correspondences = 14;
            p.wide.pose = cr::PoseParameters{0, 0, -0.8, -3.5, 4.3, 0};
            p.wide.residual_rms_mm = 1.25; p.wide.residual_max_mm = 3.5;
            p.display.width_previous_px = r.width_pixels; p.display.height_previous_px = r.height_pixels;
            p.display.right_previous_mm = static_cast<double>(r.region_um.right) / 1000.0;
            p.display.top_previous_mm = static_cast<double>(r.region_um.top) / 1000.0; p.display.bottom_previous_mm = static_cast<double>(r.region_um.bottom) / 1000.0;
            p.display.has_start_motion = true;
            p.display.start_motion.camera_motion_mm = {-3.5, 4.3};
            p.display.start_motion.rotation_clockwise_deg = -0.8;
            if (mode == Fake::band_uncovered) {
                p.refusals = {rc::Refusal::band_uncovered};
                p.refusal_reason[rc::Refusal::band_uncovered] = "bottom";
                auto& s = p.display.target_cover_shortfall;
                s.present = true; s.at_estimate = false; s.rows_top = 0; s.rows_bottom = 26; s.top_mm = 0; s.bottom_mm = 26 * 25.4 / r.dpi;
                p.detail = "no overlap band at the start pose: seam blend needs A and B on every output row";
            } else {
                p.refusals = {rc::Refusal::range_collapsed};
                p.refusal_reason[rc::Refusal::range_collapsed] = "no-width";
                p.detail = "the new raster would have no width";
            }
            return p;
        }
        p = rc::ProposeFromPose(in, pose, fit, kRecord);   // the real pieces after the estimate: the candidate and the creation check
        // What the computation before it leaves in the proposal: the wide search's pose and the raster that the fine stage ran on.
        p.wide_performed = true; p.wide.determined = true; p.wide.tiles_agreed = 21; p.wide.correspondences = 14;
        p.wide.pose = cr::PoseParameters{0, 0, 0.8, 30.0, -1.7, 0}; p.wide.residual_rms_mm = 1.25; p.wide.residual_max_mm = 3.5;
        p.fine_raster = in.active.raster;
        if (in.progress) in.progress(rc::Stage::verify);
        p.estimate.state = cr::RegistrationState::verified;
        p.estimate.has_estimate = true;
        p.verification.performed = true;
        p.verification.limit_px = in.active.registration.limits.convergence_px;
        p.verification.state = cr::RegistrationState::verified;
        p.verification.passed = true;
        switch (mode) {
        case Fake::ready: p.ready = p.candidate.has_value() && p.refusals.empty(); break;
        case Fake::check_not_trusted:
            // What the computation does when the estimator on the new profile cannot be trusted: no candidate, one refusal.
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_not_verified};
            p.verification.state = cr::RegistrationState::undetermined; p.verification.passed = false; p.verification.reasons = {"too-few-points"};
            p.verification.evidence = StoppedFirstNothingCounted();
            break;
        case Fake::check_doubtful:
            // Undetermined for want of marks AND for a sign that the placement does not fit: not "too few marks" alone.
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_not_verified};
            p.verification.state = cr::RegistrationState::undetermined; p.verification.passed = false; p.verification.reasons = {"unique-blocks", "residual-shape"};
            // The blocks are those of an estimate that V2 failed on one anchor alone (a shortage), so residual-shape is the doubt that is named.
            p.verification.evidence.unique_blocks = 6; p.verification.evidence.consistent_blocks = 6;
            p.verification.evidence.anchor_blocks = 1; p.verification.evidence.consistent_anchor_blocks = 1;
            p.verification.evidence.rival_anchor_support = 0;   // every anchor voted
            break;
        case Fake::check_failed:
            // What VerifyCandidate returns when the estimator refuses its settings.
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_not_verified};
            p.verification.state = cr::RegistrationState::undetermined; p.verification.passed = false; p.verification.reasons = {"estimate-failed"};
            break;
        case Fake::check_out_of_range:
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_not_verified};
            p.verification.state = cr::RegistrationState::out_of_envelope; p.verification.passed = false;
            break;
        case Fake::displacement:
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_displacement};
            p.verification.passed = false; p.verification.seam_displacement_px = 3.0;
            break;
        case Fake::tilt:
            p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::estimate_not_verified, rc::Refusal::tilt_exceeded};
            p.estimate.state = cr::RegistrationState::out_of_envelope; p.estimate.reasons = {"residual-shape"};
            break;
        default: break;
        }
        return p;
    };
    return c;
}

// ---- The pair ----
struct Pair {ps::Frames frames; fs::path plain_a, plain_b;};
Pair MakePair(const std::string& name) {
    const auto dir = NewFolder(name);
    Pair pair;
    pair.frames = ps::WriteFrames(dir, ps::Flat(128), ps::Flat(131));
    pair.plain_a = dir / "first.jpg"; pair.plain_b = dir / "second.jpg";
    fs::copy_file(pair.frames.a, pair.plain_a); fs::copy_file(pair.frames.b, pair.plain_b);
    return pair;
}
RecalibrationJobRequest Request(const fs::path& settings, const Pair& pair, const std::string& staging, RecalibrationComputation computation, bool plain_names = false) {
    RecalibrationJobRequest r;
    r.original_a = plain_names ? pair.plain_a : pair.frames.a;
    r.original_b = plain_names ? pair.plain_b : pair.frames.b;
    r.pair_id = "pair-0042"; r.measured_at_utc = kMeasuredAt;
    r.settings_folder = settings; r.staging_folder = root / staging;
    r.hash = kHash; r.live_view_stopped = true; r.thread_count = 2; r.now = kNow;
    r.computation = std::move(computation);
    return r;
}
bool Plain(const std::string& text) {
    // The forms of a path that must not appear: the test's root, a drive letter with either slash, the head of a UNC path (two backslashes: a
    // JSON text keeps the escaped pair, which holds them too), a home folder, the cameras' names and the file name of an original.
    for (const std::string bad : {root.string(), root.generic_string(), std::string(":\\"), std::string(":/"), std::string("\\\\"), std::string("/Users"), std::string("CAM-A"), std::string("CAM-B"), std::string("original.jpg")})
        if (!bad.empty() && Has(text, bad)) return false;
    return true;
}
// The same check for the text of a record. A record names the cameras by their aliases, as values and as keys, so an alias that is a whole
// quoted string is not a leak there. Only that is taken out: an alias inside a longer string (a path, a file name) stays and is refused as
// before, as are the places, the paths and the file name of an original.
bool PlainRecord(const std::string& text) {
    std::string rest = text;
    for (const std::string alias : {"CAM-A", "CAM-B"}) {
        const std::string quoted = "\"" + alias + "\"";
        for (auto at = rest.find(quoted); at != std::string::npos; at = rest.find(quoted, at + 1)) rest.replace(at, quoted.size(), quoted.size(), '~');
    }
    return Plain(rest);
}
void PlainRecordSelfTest() {
    CHECK(PlainRecord(R"({"referenceCamera":"CAM-A","targetCamera":"CAM-B","originalSha256":{"CAM-A":"1","CAM-B":"2"}})"));
    CHECK(!Plain(R"({"targetCamera":"CAM-B"})"));   // the check of a screen line or a log line is the same as it was
    CHECK(!PlainRecord(R"({"x":"sample-originals/CAM-A/x"})"));
    CHECK(!PlainRecord(R"({"x":"/CAM-B/"})"));
    CHECK(!PlainRecord(R"({"x":"CAM-B\\original.jpg"})"));
    CHECK(!PlainRecord(R"({"x":"original.jpg"})"));
    CHECK(!PlainRecord(R"({"x":"C:\\a\\CAM-B\\original.jpg"})"));
    CHECK(!PlainRecord(R"({"x":"C:\\temp"})"));
    CHECK(!PlainRecord(R"({"x":"/Users/someone"})"));
    CHECK(!PlainRecord(R"({"x":"C:/temp"})"));
    CHECK(!PlainRecord(R"({"x":"\\\\server\\share"})"));
    CHECK(!Plain(R"(\\server\share)"));
    CHECK(!PlainRecord(R"({"a":"CAM-A","b":"CAM-A-2"})"));
    CHECK(!PlainRecord(R"({"a":"CAM-A","b":"CAM-B/x"})"));
    CHECK(!PlainRecord("{\"x\":\"" + root.generic_string() + "/a\"}"));
}
// The roles of a record: the reference and the target camera are named by their aliases, after the pair.
void CameraFields(const std::string& text, const json::JsonValue& record) {
    CHECK(At(record, "referenceCamera").string == "CAM-A" && At(record, "targetCamera").string == "CAM-B");
    CHECK(Has(text, "\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\","));
    CHECK(Has(text, "\"pairId\":\"pair-0042\",") && text.find("\"pairId\"") < text.find("\"referenceCamera\""));
    // The two roles follow the pair's identity directly (docs/design/recalibration-from-pair.md).
    CHECK(Has(text, "\"pairId\":\"pair-0042\",\"referenceCamera\":\"CAM-A\",\"targetCamera\":\"CAM-B\","));
}
bool AllPlain(const std::vector<std::string>& lines) {
    for (const auto& l : lines) if (!Plain(l)) return false;
    return true;
}
bool OnlyClass(const RecalibrationJobOutcome& o, FindingClass k) {
    return !o.findings.empty() && std::all_of(o.findings.begin(), o.findings.end(), [&](const RecalibrationFinding& f) { return f.klass == k; });
}
bool HasCode(const RecalibrationJobOutcome& o, const std::string& code) {
    return std::any_of(o.findings.begin(), o.findings.end(), [&](const RecalibrationFinding& f) { return f.code == code; });
}

// The condition's limits of the estimator's first check (alpha 8, beta 0.3: with no outlier, V1 is passed only by 12 points or more) and of
// V2 (3 blocks). Values of this test.
cr::RegistrationLimits Limits() {
    cr::RegistrationLimits limits;
    limits.brown_lowe_alpha = 8.0;
    limits.brown_lowe_beta = 0.3;
    limits.minimum_unique_blocks = 3;
    return limits;
}
const auto kLimits = Limits();
bool Is(const std::vector<RecalibrationFinding>& findings, FindingClass klass, const char* code) {
    return findings.size() == 1 && findings[0].klass == klass && findings[0].code == code;
}

// ---- 1. The decisions, without files ----
void Decisions() {
    // Every refusal of the computation, and how it counts.
    struct Row {rc::Refusal refusal; cr::RegistrationState check; FindingClass klass;};
    const Row rows[] = {
        {rc::Refusal::no_overlap, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::band_uncovered, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::range_collapsed, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::estimate_failed, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::estimate_not_verified, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::stopped, cr::RegistrationState::verified, FindingClass::no_candidate},
        {rc::Refusal::tilt_exceeded, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::height_exceeded, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::profile_invalid, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::raster_too_large, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::raster_outside_sheet, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::creation_check_failed, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::reestimate_displacement, cr::RegistrationState::verified, FindingClass::rejected},
        {rc::Refusal::reestimate_not_verified, cr::RegistrationState::out_of_envelope, FindingClass::rejected},
        {rc::Refusal::reestimate_not_verified, cr::RegistrationState::undetermined, FindingClass::unverified},
    };
    for (const auto& row : rows) {
        rc::Proposal p;
        p.refusals = {row.refusal};
        p.verification.performed = true;
        p.verification.state = row.check;
        p.verification.reasons = {"too-few-points"};
        p.verification.evidence = StoppedFirstNothingCounted();
        const auto f = ClassifyProposal(p, kLimits);
        CHECK(f.size() == 1 && f[0].klass == row.klass && f[0].code == std::string(rc::RefusalCode(row.refusal)));
    }
    {   // The reason that comes with a refusal is the finding's reason (a code of the closed sets), or nothing.
        const struct {rc::Refusal refusal; const char* reason;} given[] = {
            {rc::Refusal::no_overlap, "tied-starts"}, {rc::Refusal::band_uncovered, "top-and-bottom"}, {rc::Refusal::range_collapsed, "no-width"}};
        for (const auto& g : given) {
            rc::Proposal p;
            p.refusals = {g.refusal};
            CHECK(ClassifyProposal(p, kLimits).front().reason.empty());
            p.refusal_reason[g.refusal] = g.reason;
            const auto f = ClassifyProposal(p, kLimits);
            CHECK(f.size() == 1 && f[0].klass == FindingClass::no_candidate && f[0].reason == g.reason && f[0].code == std::string(rc::RefusalCode(g.refusal)));
        }
        // A reason belongs to the refusal it came with: another refusal's reason is not borrowed.
        rc::Proposal p;
        p.refusals = {rc::Refusal::no_overlap, rc::Refusal::range_collapsed};
        p.refusal_reason[rc::Refusal::range_collapsed] = "no-width";
        const auto f = ClassifyProposal(p, kLimits);
        CHECK(f.size() == 2 && f[0].reason.empty() && f[1].reason == "no-width");
    }
    {   // None of the three refusals that say "nothing was made" can be confirmed: not with the warning, not on its own, not beside the one
        // refusal that can (a check that lacked marks), and not by rebuilding the candidate from a pose.
        for (const auto refusal : {rc::Refusal::no_overlap, rc::Refusal::band_uncovered, rc::Refusal::range_collapsed}) {
            rc::Proposal alone;
            alone.refusals = {refusal};
            alone.verification.performed = true; alone.verification.state = cr::RegistrationState::undetermined; alone.verification.reasons = {"too-few-points"};
            alone.verification.evidence = StoppedFirstNothingCounted();
            alone.has_pose = true; alone.estimate_record_text = kRecord;
            CHECK(!OnlyUnverifiedCheck(alone, kLimits));
            auto beside = alone;
            beside.refusals = {rc::Refusal::reestimate_not_verified, refusal};
            CHECK(!OnlyUnverifiedCheck(beside, kLimits));
            beside.refusals = {refusal, rc::Refusal::reestimate_not_verified};
            CHECK(!OnlyUnverifiedCheck(beside, kLimits));
            for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm}) {
                CHECK(DecideVerdict(ClassifyProposal(alone, kLimits), policy, false) == RecalibrationVerdict::unusable);
                CHECK(DecideVerdict(ClassifyProposal(beside, kLimits), policy, false) == RecalibrationVerdict::unusable);
                // Even if a candidate were there, a finding that is not "unverified" decides.
                CHECK(DecideVerdict(ClassifyProposal(alone, kLimits), policy, true) == RecalibrationVerdict::unusable);
                CHECK(DecideVerdict(ClassifyProposal(beside, kLimits), policy, true) == RecalibrationVerdict::unusable);
            }
        }
    }
    {   // The mat path's refusal: each of the codes of the mat stage is rejected with its own code as the reason, and none of them can be confirmed.
        using MatRefusal = rc::mat::Refusal;
        const MatRefusal codes[] = {
            MatRefusal::invalid_input, MatRefusal::not_positively_oriented, MatRefusal::alignment_spread_over_line, MatRefusal::alignment_fraction_over_line,
            MatRefusal::alignment_second_close, MatRefusal::shape_degenerate, MatRefusal::frame_degenerate, MatRefusal::tilt_exceeded, MatRefusal::tilt_boundary,
            MatRefusal::bottom_cut_exceeded, MatRefusal::right_edge_unmeasurable, MatRefusal::right_edge_exceeded, MatRefusal::right_edge_too_few_nodes};
        CHECK(sizeof(codes) / sizeof(codes[0]) == 13);
        for (const auto code : codes) {
            const std::string text(rc::mat::RefusalCode(code));
            CHECK(text.rfind("mat-", 0) == 0);
            rc::Proposal alone;
            alone.refusals = {rc::Refusal::mat_refused};
            alone.refusal_reason[rc::Refusal::mat_refused] = text;
            // A check that lacked marks and a pose to rebuild from, as for the refusals above: the mat path's refusal must not let it through.
            alone.verification.performed = true; alone.verification.state = cr::RegistrationState::undetermined; alone.verification.reasons = {"too-few-points"};
            alone.verification.evidence = StoppedFirstNothingCounted();
            alone.has_pose = true; alone.estimate_record_text = kRecord;
            const auto f = ClassifyProposal(alone, kLimits);
            CHECK(f.size() == 1 && f[0].klass == FindingClass::rejected && f[0].code == "mat-refused" && f[0].reason == text);
            CHECK(!OnlyUnverifiedCheck(alone, kLimits));
            // Beside a refusal of the path of one camera, in either order.
            for (const auto other : {rc::Refusal::no_overlap, rc::Refusal::reestimate_not_verified}) {
                auto beside = alone;
                beside.refusals = {rc::Refusal::mat_refused, other};
                auto fb = ClassifyProposal(beside, kLimits);
                CHECK(fb.size() == 2 && fb[0].klass == FindingClass::rejected && fb[0].reason == text);
                CHECK(!OnlyUnverifiedCheck(beside, kLimits));
                beside.refusals = {other, rc::Refusal::mat_refused};
                fb = ClassifyProposal(beside, kLimits);
                CHECK(fb.size() == 2 && fb[1].klass == FindingClass::rejected && fb[1].code == "mat-refused" && fb[1].reason == text);
                CHECK(!OnlyUnverifiedCheck(beside, kLimits));
                for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm})
                    for (const bool has_candidate : {false, true})
                        CHECK(DecideVerdict(ClassifyProposal(beside, kLimits), policy, has_candidate) == RecalibrationVerdict::unusable);
            }
            for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm})
                for (const bool has_candidate : {false, true})
                    CHECK(DecideVerdict(f, policy, has_candidate) == RecalibrationVerdict::unusable);
        }
        // Without a lower-level reason the reason is empty (nothing is borrowed from another refusal).
        rc::Proposal bare;
        bare.refusals = {rc::Refusal::mat_refused, rc::Refusal::range_collapsed};
        bare.refusal_reason[rc::Refusal::range_collapsed] = "no-width";
        const auto fbare = ClassifyProposal(bare, kLimits);
        CHECK(fbare.size() == 2 && fbare[0].klass == FindingClass::rejected && fbare[0].reason.empty() && fbare[1].reason == "no-width");
    }
    {   // The estimator's first reason sharpens the finding.
        rc::Proposal p;
        p.refusals = {rc::Refusal::estimate_not_verified};
        p.estimate.reasons = {"unique-blocks", "too-few-points"};
        CHECK(ClassifyProposal(p, kLimits).front().reason == "unique-blocks");
        rc::Proposal q;
        q.refusals = {rc::Refusal::reestimate_not_verified};
        q.verification.state = cr::RegistrationState::undetermined;
        q.verification.reasons = {"too-few-points"};
        q.verification.evidence = StoppedFirstNothingCounted();
        CHECK(ClassifyProposal(q, kLimits).front().reason == "too-few-points");
    }
    {   // #456 Q27: the estimate of the pair, when it is undetermined, is told by the same function as the check and the sample: a lack of marks
        // keeps the code estimate-not-verified; a sign that the placement does not fit (or a computation that did not finish) is estimate-doubtful.
        struct Case {const char* name; cr::RegistrationState state; std::vector<std::string> reasons; std::uint32_t inliers, points, u, c, a, ca, r, outer;
            const char* code; const char* reason; const char* sentence;};
        const Case cases[] = {
            {"unique-blocks, S1 (the coarse stage stopped on the number of blocks)", cr::RegistrationState::undetermined, {"unique-blocks"}, 0, 0, 2, 0, 1, 0, 0, 1,
                "estimate-not-verified", "unique-blocks", "模様が足りません"},
            {"unique-blocks, S2 (V2 failed on the number of anchors alone)", cr::RegistrationState::undetermined, {"unique-blocks"}, 0, 0, 6, 6, 1, 1, 0, 1,
                "estimate-not-verified", "unique-blocks", "模様が足りません"},
            {"unique-blocks, more than half of the blocks disagree", cr::RegistrationState::undetermined, {"unique-blocks"}, 0, 0, 8, 3, 8, 3, 0, 1,
                "estimate-doubtful", "unique-blocks", "互いに合いませんでした"},
            {"unique-blocks, an anchor pointed to another place", cr::RegistrationState::undetermined, {"unique-blocks"}, 0, 0, 6, 6, 2, 2, 1, 1,
                "estimate-doubtful", "unique-blocks", "互いに合いませんでした"},
            {"too-few-points, nothing counted on the first measurement (T0)", cr::RegistrationState::undetermined, {"too-few-points"}, 0, 0, 0, 0, 0, 0, 0, 1,
                "estimate-not-verified", "too-few-points", "位置を測れる点が足りません"},
            {"too-few-points, stopped on the second measurement", cr::RegistrationState::undetermined, {"too-few-points"}, 0, 0, 0, 0, 0, 0, 0, 2,
                "estimate-doubtful", "too-few-points", "位置を測れる点が足りません"},   // the code is the doubt's; the sentence is the lack of points, not "disagreed"
            {"brown-lowe, few points (the boundary: 11 points of 11 inliers)", cr::RegistrationState::undetermined, {"brown-lowe"}, 11, 11, 0, 0, 0, 0, 0, 1,
                "estimate-not-verified", "brown-lowe", "位置を測れた点が少なく"},
            {"brown-lowe, many points off (12 of 30)", cr::RegistrationState::undetermined, {"brown-lowe"}, 12, 30, 0, 0, 0, 0, 0, 1,
                "estimate-doubtful", "brown-lowe", "位置を測った点の多くが外れていて"},
            {"the computation did not finish", cr::RegistrationState::undetermined, {"time-budget"}, 0, 0, 0, 0, 0, 0, 0, 1,
                "estimate-doubtful", "time-budget", "位置の計算が時間内に終わりませんでした"},
            {"the computation failed half way", cr::RegistrationState::undetermined, {"estimate-failed"}, 0, 0, 0, 0, 0, 0, 0, 1,
                "estimate-doubtful", "estimate-failed", "位置の計算が途中で失敗しました"},
            {"a shortage and a doubt", cr::RegistrationState::undetermined, {"unique-blocks", "residual-shape"}, 0, 0, 6, 6, 1, 1, 0, 1,
                "estimate-doubtful", "residual-shape", "一つの平面として合いませんでした"},
            {"no reason at all stays as it was", cr::RegistrationState::undetermined, {}, 0, 0, 0, 0, 0, 0, 0, 1,
                "estimate-not-verified", "", "位置を確かに決められませんでした"},
            {"a pose out of range stays as it was (its reason is not read again)", cr::RegistrationState::out_of_envelope, {"residual-shape"}, 0, 0, 0, 0, 0, 0, 0, 1,
                "estimate-not-verified", "residual-shape", "一つの平面として合いませんでした"},
        };
        for (const auto& k : cases) {
            rc::Proposal p;
            p.refusals = {rc::Refusal::estimate_not_verified};
            p.estimate.state = k.state; p.estimate.reasons = k.reasons;
            auto& d = p.estimate.diagnostics;
            d.inliers = k.inliers; d.points = k.points; d.unique_blocks = k.u; d.consistent_blocks = k.c; d.anchor_blocks = k.a; d.consistent_anchor_blocks = k.ca;
            d.coarse_vote.rival_anchor_support = k.r; d.outer_iterations = k.outer;
            const auto f = ClassifyProposal(p, kLimits);
            if (!(f.size() == 1 && f[0].klass == FindingClass::no_candidate && f[0].code == k.code && f[0].reason == k.reason)) std::cerr << "case: " << k.name << std::endl;
            CHECK(f.size() == 1 && f[0].klass == FindingClass::no_candidate && f[0].code == k.code && f[0].reason == k.reason);
            const auto sentence = RecalibrationFindingSentence(f.front());
            if (sentence.reason.find(k.sentence) == std::string::npos) std::cerr << "sentence of case: " << k.name << std::endl;
            CHECK(sentence.reason.find(k.sentence) != std::string::npos);
            // Neither code can be confirmed, with a warning or without, and the cases agree with the one decision in m2.
            for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm})
                for (const bool has_candidate : {false, true}) CHECK(DecideVerdict(f, policy, has_candidate) == RecalibrationVerdict::unusable);
            CHECK(!OnlyUnverifiedCheck(p, kLimits));
            if (k.state == cr::RegistrationState::undetermined && !k.reasons.empty())
                CHECK((std::string(k.code) == "estimate-not-verified") == cr::AssessEvidenceShortage(p.estimate, kLimits).shortage_only);
        }
    }
    // The check on the new profile when it is undetermined: told by ALL of its reasons (the table of the ruling, one function in m2).
    {
        // u, c, a, ca, r: the block counts (unique, consistent, anchors, consistent anchors) and the vote's rival anchors that tell the two
        // sources of unique-blocks apart. r not given is "not carried" (the value EvidenceCounts starts with), which is a doubt.
        // outer: the outer iteration in which the fine stage stopped, read for too-few-points only; not given is "not carried" too.
        struct Case {const char* name; std::vector<std::string> reasons; std::uint32_t inliers, points; FindingClass klass; const char* code; const char* reason;
            std::uint32_t u{}, c{}, a{}, ca{}, r{std::numeric_limits<std::uint32_t>::max()}, outer{kNotCarried};};
        const Case cases[] = {
            {"one reason of the family", {"unique-blocks"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "unique-blocks", 6, 6, 1, 1, 0},
            {"unique-blocks, the coarse stage stopped on the number of blocks", {"unique-blocks"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "unique-blocks", 2, 0, 1, 0, 0},
            {"unique-blocks, S2 and an anchor pointed to another place than the vote's winner", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks", 6, 6, 2, 2, 1},
            {"unique-blocks, S1 and an anchor pointed to another place than the vote's winner", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks", 2, 0, 2, 0, 1},
            {"unique-blocks, S2 and the rival was not carried", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks", 6, 6, 1, 1},
            {"unique-blocks, more than half of the blocks disagree", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks", 8, 3, 8, 3, 0},
            {"unique-blocks, the only anchor was dropped", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks", 6, 5, 1, 0, 0},
            {"unique-blocks, no counts carried", {"unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "unique-blocks"},
            {"every reason of the family", {"coarse-no-unique-blocks", "repeating-only", "too-few-points", "prediction-uncertain", "too-dark"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "coarse-no-unique-blocks", 0, 0, 0, 0, 0, 1},
            {"too-few-points, nothing counted and no vote", {"too-few-points"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "too-few-points", 0, 0, 0, 0, 0, 1},
            {"too-few-points, nothing counted and the rival not carried (counts that were not carried)", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 0, 0, 0, 0, kNotCarried, 1},
            {"too-few-points, the blocks that were counted agree", {"too-few-points"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "too-few-points", 8, 8, 8, 8, 0, 1},
            {"too-few-points, the blocks that were counted agree, stopped on the second measurement", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 8, 8, 8, 8, 0, 2},
            {"too-few-points, the blocks that were counted agree, the outer iteration not carried", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 8, 8, 8, 8, 0},
            {"too-few-points, the counts V2 fails on the anchors alone", {"too-few-points"}, 0, 0, FindingClass::unverified, "reestimate-not-verified", "too-few-points", 6, 6, 1, 1, 0, 1},
            {"too-few-points, more than half of the blocks disagree", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 8, 3, 8, 3, 0, 1},
            {"too-few-points, an anchor pointed to another place", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 6, 6, 2, 2, 1, 1},
            {"too-few-points, the rival was not carried", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 6, 6, 2, 2, kNotCarried, 1},
            {"too-few-points, an anchor was dropped", {"too-few-points"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "too-few-points", 6, 5, 2, 1, 0, 1},
            {"a shortage and a doubt", {"unique-blocks", "residual-shape"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "residual-shape", 6, 6, 1, 1, 0},
            {"a doubt first", {"residual-shape", "unique-blocks"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "residual-shape", 6, 6, 1, 1, 0},
            {"a code nobody knows", {"a-code-nobody-knows"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "a-code-nobody-knows"},
            {"a shortage and a code nobody knows", {"unique-blocks", "a-code-nobody-knows"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "a-code-nobody-knows", 6, 6, 1, 1, 0},
            {"no reason", {}, 0, 0, FindingClass::rejected, "reestimate-doubtful", ""},
            {"the estimate failed", {"estimate-failed"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "estimate-failed"},
            {"the displacement could not be found", {"displacement-failed"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "displacement-failed"},
            {"brown-lowe, few points (the boundary: 11 points of 11 inliers)", {"brown-lowe"}, 11, 11, FindingClass::unverified, "reestimate-not-verified", "brown-lowe"},
            {"brown-lowe, few points beside a few outliers", {"brown-lowe"}, 5, 11, FindingClass::unverified, "reestimate-not-verified", "brown-lowe"},
            {"brown-lowe, the same inliers among outliers (11 of 40)", {"brown-lowe"}, 11, 40, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, 11 of 12 points: the outlier decides", {"brown-lowe"}, 11, 12, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, 12 of 12", {"brown-lowe"}, 12, 12, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, 12 of 30", {"brown-lowe"}, 12, 30, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, nothing counted", {"brown-lowe"}, 0, 0, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, no inlier", {"brown-lowe"}, 0, 5, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe, more inliers than points", {"brown-lowe"}, 11, 5, FindingClass::rejected, "reestimate-doubtful", "brown-lowe"},
            {"brown-lowe beside a shortage", {"unique-blocks", "brown-lowe"}, 5, 9, FindingClass::unverified, "reestimate-not-verified", "unique-blocks", 6, 6, 1, 1, 0},
            {"brown-lowe beside a doubt", {"brown-lowe", "starts-disagree"}, 5, 9, FindingClass::rejected, "reestimate-doubtful", "starts-disagree"},
        };
        for (const auto& c : cases) {
            rc::Proposal p;
            p.refusals = {rc::Refusal::reestimate_not_verified};
            p.verification.performed = true; p.verification.state = cr::RegistrationState::undetermined;
            p.verification.reasons = c.reasons; p.verification.inliers = c.inliers; p.verification.points = c.points;
            const auto evidence = [&] {
                cr::EvidenceCounts e;
                e.inliers = c.inliers; e.points = c.points; e.unique_blocks = c.u; e.consistent_blocks = c.c; e.anchor_blocks = c.a; e.consistent_anchor_blocks = c.ca; e.rival_anchor_support = c.r; e.outer_iterations = c.outer;
                return e;
            }();
            p.verification.evidence = evidence;
            const auto f = ClassifyProposal(p, kLimits);
            if (!(f.size() == 1 && f[0].klass == c.klass && f[0].code == c.code && f[0].reason == c.reason)) std::cerr << "case: " << c.name << std::endl;
            CHECK(f.size() == 1 && f[0].klass == c.klass && f[0].code == c.code && f[0].reason == c.reason);
            // The decision to rebuild and offer the calibration as unchecked is the same one.
            p.has_pose = true; p.estimate_record_text = kRecord;
            CHECK(OnlyUnverifiedCheck(p, kLimits) == (c.klass == FindingClass::unverified));
            // The sample's estimate is told by the same function: the same reasons give the same class.
            RecalibrationSampleFacts s;
            s.composed = true; s.estimate = cr::RegistrationState::undetermined; s.gate = gate::GateState::pass;
            s.estimate_reasons = c.reasons; s.estimate_evidence = evidence;
            const auto g = ClassifySample(s, kLimits);
            CHECK(g.size() == 1 && g[0].klass == c.klass && g[0].code == (c.klass == FindingClass::unverified ? "sample-estimate-undetermined" : "sample-estimate-doubtful"));
        }
        // The same inliers are read against the condition's limits: without them brown-lowe is a doubt.
        rc::Proposal p;
        p.refusals = {rc::Refusal::reestimate_not_verified};
        p.verification.performed = true; p.verification.state = cr::RegistrationState::undetermined;
        p.verification.reasons = {"brown-lowe"}; p.verification.inliers = 11; p.verification.points = 11;
        p.verification.evidence.inliers = 11; p.verification.evidence.points = 11;
        CHECK(ClassifyProposal(p, kLimits).front().klass == FindingClass::unverified);
        CHECK(ClassifyProposal(p, cr::RegistrationLimits{}).front().klass == FindingClass::rejected);
    }
    // Only a check that could not be made for want of marks, with a pose to rebuild from, is rebuilt and offered as unchecked.
    {
        rc::Proposal p;
        p.refusals = {rc::Refusal::reestimate_not_verified};
        p.verification.performed = true; p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"too-few-points"};
        p.verification.evidence = StoppedFirstNothingCounted();
        p.has_pose = true; p.estimate_record_text = kRecord;
        CHECK(OnlyUnverifiedCheck(p, kLimits));
        auto no_pose = p; no_pose.has_pose = false;
        auto no_record = p; no_record.estimate_record_text.clear();
        auto wrong = p; wrong.verification.state = cr::RegistrationState::out_of_envelope;
        auto doubt = p; doubt.verification.reasons = {"too-few-points", "fit-failed"};
        auto silent = p; silent.verification.reasons.clear();
        auto more = p; more.refusals.push_back(rc::Refusal::tilt_exceeded);
        auto ready = p; ready.ready = true;
        CHECK(!OnlyUnverifiedCheck(no_pose, kLimits) && !OnlyUnverifiedCheck(no_record, kLimits) && !OnlyUnverifiedCheck(wrong, kLimits) && !OnlyUnverifiedCheck(doubt, kLimits) &&
            !OnlyUnverifiedCheck(silent, kLimits) && !OnlyUnverifiedCheck(more, kLimits) && !OnlyUnverifiedCheck(ready, kLimits));
    }
    // The sample: the gate and the estimate.
    {
        RecalibrationSampleFacts s;
        s.composed = true; s.estimate = cr::RegistrationState::verified; s.gate = gate::GateState::pass;
        CHECK(ClassifySample(s, kLimits).empty());
        auto one = [&](auto edit, SuspectContentPolicy policy = kRecalibrationSuspectContentPolicy) { auto t = s; edit(t); return ClassifySample(t, kLimits, policy); };
        // A gate whose own setting is inconsistent did not check anything: it is never confirmed. One that did not run is the same, whatever
        // the cause; the cause (time-budget, stage-failed, or nothing found) is carried in the reason.
        auto f = one([](auto& t) { t.gate = gate::GateState::undetermined; t.gate_findings = {"gate-undetermined"}; });
        CHECK(Is(f, FindingClass::rejected, "gate-undetermined"));
        f = one([](auto& t) { t.gate = gate::GateState::undetermined; t.gate_findings = {"placement-unverified", "gate-undetermined"}; });
        CHECK(f.size() == 2 && f[0].klass == FindingClass::unverified && f[1].klass == FindingClass::rejected &&
            DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
        for (const char* why : {"time-budget", "stage-failed", ""}) {
            f = one([&](auto& t) { t.gate = gate::GateState::not_run; t.gate_skipped_reason = why; });
            CHECK(Is(f, FindingClass::rejected, "gate-not-run") && f[0].reason == why &&
                DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
        }
        // Only `pass` passes: a state that is not known here is not trusted.
        f = one([](auto& t) { t.gate = static_cast<gate::GateState>(99); t.gate_findings = {"nothing-measured"}; });
        CHECK(Is(f, FindingClass::rejected, "gate-unknown"));
        // What was not measured stays a doubt that a person may decide (the other states that findings explain).
        f = one([](auto& t) { t.gate = gate::GateState::undetermined; t.gate_findings = {"dx-unmeasured"}; });
        CHECK(Is(f, FindingClass::unverified, "gate-dx-unmeasured"));
        f = one([](auto& t) { t.gate = gate::GateState::fail; t.gate_cause = gate::GateCause::unmeasurable; t.gate_findings = {"nothing-measured"}; });
        CHECK(Is(f, FindingClass::unverified, "gate-nothing-measured"));
        // Over the line (an excess that was measured): by the state and the cause, whatever the findings say.
        for (const auto cause : {gate::GateCause::lift, gate::GateCause::pose, gate::GateCause::displacement, gate::GateCause::none}) {
            f = one([&](auto& t) { t.gate = gate::GateState::fail; t.gate_cause = cause; });
            CHECK(Is(f, FindingClass::rejected, "gate-fail"));
            f = one([&](auto& t) { t.gate = gate::GateState::fail; t.gate_cause = cause; t.gate_findings = {"nothing-measured"}; });
            CHECK(Is(f, FindingClass::rejected, "gate-fail"));
        }
        f = one([](auto& t) { t.estimate = cr::RegistrationState::out_of_envelope; });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-out-of-envelope"));
        // The blocks of an estimate that V2 failed on one anchor alone: a shortage of marks. More than half of the blocks in disagreement,
        // or an anchor that was dropped from the fit, is a doubt whatever the gate says.
        const auto few_anchors = [](auto& t) {
            t.estimate = cr::RegistrationState::undetermined; t.estimate_reasons = {"unique-blocks"};
            t.estimate_evidence.unique_blocks = 6; t.estimate_evidence.consistent_blocks = 6;
            t.estimate_evidence.anchor_blocks = 1; t.estimate_evidence.consistent_anchor_blocks = 1;
            t.estimate_evidence.rival_anchor_support = 0;   // every anchor voted
        };
        f = one(few_anchors);
        CHECK(Is(f, FindingClass::unverified, "sample-estimate-undetermined"));
        f = one([&](auto& t) {
            few_anchors(t);
            t.estimate_evidence.unique_blocks = 8; t.estimate_evidence.consistent_blocks = 3; t.estimate_evidence.anchor_blocks = 8; t.estimate_evidence.consistent_anchor_blocks = 3;
        });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "unique-blocks");
        f = one([&](auto& t) { few_anchors(t); t.estimate_evidence.consistent_anchor_blocks = 0; });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "unique-blocks");
        // An anchor that pointed to another place than the vote's winner: a doubt, and the same when the rival was not carried.
        f = one([&](auto& t) {
            few_anchors(t);
            t.estimate_evidence.anchor_blocks = 2; t.estimate_evidence.consistent_anchor_blocks = 2; t.estimate_evidence.rival_anchor_support = 1;
        });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "unique-blocks");
        f = one([&](auto& t) { few_anchors(t); t.estimate_evidence.rival_anchor_support = std::numeric_limits<std::uint32_t>::max(); });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "unique-blocks");
        f = one([&](auto& t) { few_anchors(t); t.gate = gate::GateState::fail; });   // a failure beside a doubt stays a failure
        CHECK(f.size() == 2 && f[1].klass == FindingClass::rejected && f[1].code == "gate-fail");
        // A seam over the gate's line, measured, while the check of the computation and the sample's own estimate were both verified: a
        // finding that a person decides on (the line and the gate's decision stay the gate's own). Anything else about the estimates, any other
        // cause, and the policy `reject` give the rejection of before.
        {
            const auto nothing = [](auto&) {};
            const auto over = [&](gate::GateCause cause, auto more) {
                return one([&](auto& t) {
                    t.candidate_check_verified = true; t.gate = gate::GateState::fail; t.gate_cause = cause;
                    t.gate_reasons = {"seam-misalignment"}; t.gate_maximum_measured = true;   // a measured misalignment and nothing else
                    more(t);
                });
            };
            const auto measured_causes = {gate::GateCause::lift, gate::GateCause::pose, gate::GateCause::displacement};
            for (const auto cause : measured_causes) {
                f = over(cause, nothing);
                CHECK(Is(f, FindingClass::unverified, "gate-line-not-met") && f[0].reason.empty());
                CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
                CHECK(DecideVerdict(f, UnverifiedPolicy::refuse_to_confirm, true) == RecalibrationVerdict::unusable);
                CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, false) == RecalibrationVerdict::unusable);
                // The gate's own findings are read for an excess too (#468). One that is never offered leaves a rejection, whatever the policy about
                // suspect content; one that is offered is its own finding after the excess, and the person decides on all of them.
                const auto beside = [&](std::vector<std::string> own, SuspectContentPolicy policy) {
                    return one([&](auto& t) {
                        t.candidate_check_verified = true; t.gate = gate::GateState::fail; t.gate_cause = cause; t.gate_reasons = {"seam-misalignment"}; t.gate_maximum_measured = true;
                        t.gate_findings = std::move(own);
                    }, policy);
                };
                for (const auto policy : {SuspectContentPolicy::allow_with_warning, SuspectContentPolicy::reject}) {
                    for (const char* own : {"transition-outside-band", "gate-undetermined", "something-new"}) {
                        f = beside({own}, policy);
                        CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                        CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
                        f = beside({"content-unmeasured", own}, policy);
                        CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                    }
                    for (const auto& [own, code] : std::vector<std::pair<std::string, std::string>>{{"nothing-measured", "gate-nothing-measured"},
                             {"content-unmeasured", "gate-content-unmeasured"}, {"dx-unmeasured", "gate-dx-unmeasured"}, {"placement-unverified", "gate-placement-unverified"}}) {
                        f = beside({own, own}, policy);
                        CHECK(f.size() == 2 && f[0].klass == FindingClass::unverified && f[0].code == "gate-line-not-met" && f[1].klass == FindingClass::unverified && f[1].code == code);
                        CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
                        CHECK(DecideVerdict(f, UnverifiedPolicy::refuse_to_confirm, true) == RecalibrationVerdict::unusable);
                    }
                }
                // A point near the line that a second measurement did not confirm, beside the excess: the same finding as when the seam could not be measured.
                f = beside({"unconfirmed-content", "content-unmeasured"}, SuspectContentPolicy::reject);
                CHECK(f.size() == 3 && f[0].code == "gate-line-not-met" && f[1].klass == FindingClass::unverified && f[1].code == "gate-line-unconfirmed" && f[2].code == "gate-content-unmeasured");
                CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
                f = beside({"unconfirmed-content"}, SuspectContentPolicy::allow_with_warning);
                CHECK(f.size() == 2 && f[0].code == "gate-line-not-met" && f[1].klass == FindingClass::unverified && f[1].code == "gate-unconfirmed-content");
                // Content in one camera only is offered by the policy about suspect content alone.
                f = beside({"one-sided-content"}, SuspectContentPolicy::reject);
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                f = beside({"one-sided-content"}, SuspectContentPolicy::allow_with_warning);
                CHECK(f.size() == 2 && f[0].code == "gate-line-not-met" && f[1].klass == FindingClass::unverified && f[1].code == "gate-one-sided-content");
                // Beside an excess that is not offered (an estimate that is not verified, the policy of before), the findings are not listed: one rejection.
                f = one([&](auto& t) { t.gate = gate::GateState::fail; t.gate_cause = cause; t.gate_reasons = {"seam-misalignment"}; t.gate_maximum_measured = true; t.gate_findings = {"content-unmeasured"}; });
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                {
                    auto t = s; t.candidate_check_verified = true; t.gate = gate::GateState::fail; t.gate_cause = cause; t.gate_reasons = {"seam-misalignment"}; t.gate_maximum_measured = true;
                    t.gate_findings = {"content-unmeasured"};
                    f = ClassifySample(t, kLimits, kRecalibrationSuspectContentPolicy, LineNotMetPolicy::reject);
                    CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                }
                // What the seam gate's reasons say: a measured misalignment alone is a measured excess. A prediction, a placement that the
                // surroundings contradict, a transition outside the band, a reason that is not known, or no misalignment among them: not.
                for (const auto& reasons : std::vector<std::vector<std::string>>{
                         {"global-placement-mismatch"}, {"predicted-misalignment"}, {"something-new"}, {},
                         {"seam-misalignment", "transition-outside-band"}, {"seam-misalignment", "predicted-misalignment"},
                         {"seam-misalignment", "global-placement-mismatch"}, {"seam-misalignment", "something-new"}, {"unmeasurable-content"}}) {
                    f = over(cause, [&](auto& t) { t.gate_reasons = reasons; });
                    CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                }
                // The other reasons that the gate knows do not make an excess less measured.
                f = over(cause, [](auto& t) { t.gate_reasons = {"seam-misalignment", "unmeasurable-content", "no-measurable-block", "unpredicted-empty-block", "global-placement-unverified"}; });
                CHECK(Is(f, FindingClass::unverified, "gate-line-not-met"));
                // A maximum that is not a measured one (a prediction, or no result of the seam gate to say so): the number in the sentence would be wrong.
                f = over(cause, [](auto& t) { t.gate_maximum_measured = false; });
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                // The default facts say nothing of the reasons: the safe side.
                f = one([&](auto& t) { t.candidate_check_verified = true; t.gate = gate::GateState::fail; t.gate_cause = cause; });
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                // Both estimates verified is the only way in: a sample estimate that is undetermined for want of marks stays a rejection of the excess, and
                // the same sample with a verified estimate is the line-not-met.
                f = over(cause, [&](auto& t) { few_anchors(t); });
                CHECK(f.size() == 2 && f[0].code == "sample-estimate-undetermined" && f[1].code == "gate-fail");
                f = over(cause, [&](auto& t) { few_anchors(t); t.estimate = cr::RegistrationState::verified; });
                CHECK(Is(f, FindingClass::unverified, "gate-line-not-met"));
                f = over(cause, [](auto& t) { t.candidate_check_verified = false; });
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                f = over(cause, nothing);
                CHECK(Is(f, FindingClass::unverified, "gate-line-not-met"));
                // The policy that gives back the answer of before.
                auto t = s; t.candidate_check_verified = true; t.gate = gate::GateState::fail; t.gate_cause = cause; t.gate_reasons = {"seam-misalignment"}; t.gate_maximum_measured = true;
                f = ClassifySample(t, kLimits, kRecalibrationSuspectContentPolicy, LineNotMetPolicy::reject);
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                f = ClassifySample(t, kLimits, kRecalibrationSuspectContentPolicy, LineNotMetPolicy::allow_with_warning);
                CHECK(Is(f, FindingClass::unverified, "gate-line-not-met"));
                // The check of the computation was not verified (the default of the facts): the excess is a rejection.
                f = one([&](auto& u) { u.gate = gate::GateState::fail; u.gate_cause = cause; });
                CHECK(Is(f, FindingClass::rejected, "gate-fail"));
                // The sample's estimate was not verified: a doubt, a shortage of marks and a pose out of range all leave the excess a rejection.
                f = over(cause, [&](auto& u) { few_anchors(u); });
                CHECK(f.size() == 2 && f[0].klass == FindingClass::unverified && f[0].code == "sample-estimate-undetermined" &&
                    f[1].klass == FindingClass::rejected && f[1].code == "gate-fail" &&
                    DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
                f = over(cause, [](auto& u) { u.estimate = cr::RegistrationState::undetermined; u.estimate_reasons = {"residual-shape"}; });
                CHECK(f.size() == 2 && f[0].klass == FindingClass::rejected && f[0].code == "sample-estimate-doubtful" && f[1].klass == FindingClass::rejected && f[1].code == "gate-fail");
                f = over(cause, [](auto& u) { u.estimate = cr::RegistrationState::out_of_envelope; });
                CHECK(f.size() == 2 && f[0].code == "sample-estimate-out-of-envelope" && f[1].klass == FindingClass::rejected && f[1].code == "gate-fail");
            }
            // An excess with no cause is not a measured excess; a seam that could not be measured and a passed gate are not changed by the flag.
            f = over(gate::GateCause::none, nothing);
            CHECK(Is(f, FindingClass::rejected, "gate-fail"));
            f = over(gate::GateCause::unmeasurable, [](auto& u) { u.gate_findings = {"nothing-measured"}; });
            CHECK(Is(f, FindingClass::unverified, "gate-nothing-measured"));
            f = over(gate::GateCause::unmeasurable, [](auto& u) { u.gate_findings = {"transition-outside-band"}; });
            CHECK(Is(f, FindingClass::rejected, "gate-transition-outside-band"));
            f = one([](auto& t) { t.candidate_check_verified = true; });
            CHECK(f.empty());
            // The lines that stop a calibration are findings of the computation and stay stops beside this one.
            const RecalibrationFinding line_not_met{FindingClass::unverified, "gate-line-not-met", {}};
            for (const char* stop : {"tilt-exceeded", "height-exceeded", "creation-check-failed", "raster-outside-sheet", "reestimate-displacement", "reestimate-doubtful"})
                CHECK(DecideVerdict({RecalibrationFinding{FindingClass::rejected, stop, {}}, line_not_met}, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({RecalibrationFinding{FindingClass::no_candidate, "band-uncovered", {}}, line_not_met}, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({line_not_met}, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
            // The answer in force (one constant, one place).
            CHECK(kRecalibrationLineNotMetPolicy == LineNotMetPolicy::allow_with_warning);
            const RecalibrationJobRequest fresh_line;
            CHECK(fresh_line.line_not_met_policy == kRecalibrationLineNotMetPolicy);
            // What counts as "the check of the computation was verified": a ready proposal whose check ran, passed and said verified.
            rc::Proposal p;
            p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
            CHECK(CandidateCheckVerified(p));
            auto not_ready = p; not_ready.ready = false;
            auto not_run = p; not_run.verification.performed = false;
            auto not_passed = p; not_passed.verification.passed = false;
            auto undetermined = p; undetermined.verification.state = cr::RegistrationState::undetermined;
            auto out_of_range = p; out_of_range.verification.state = cr::RegistrationState::out_of_envelope;
            CHECK(!CandidateCheckVerified(rc::Proposal{}) && !CandidateCheckVerified(not_ready) && !CandidateCheckVerified(not_run) && !CandidateCheckVerified(not_passed) &&
                !CandidateCheckVerified(undetermined) && !CandidateCheckVerified(out_of_range));
            // What the sample's seam asks of that check (#468): the same, or a candidate that the computation kept when the check's estimate was verified
            // and only its displacement was over the line. No candidate, another refusal beside it, or an estimate that was not verified: not.
            CHECK(CandidateCheckEstimateHeld(p) && !CandidateCheckEstimateHeld(rc::Proposal{}) && !CandidateCheckEstimateHeld(not_passed));
            // A candidate that only has to be there (no field of it is read here). It is written out because a candidate cannot be made
            // empty: the render parameters of its binding have no default.
            const render::CameraProjection no_camera{render::CameraIntrinsics{0, 0, 0, 0}, render::LensDistortion{0, 0, 0, 0, 0}, render::Matrix3{}};
            auto kept = not_passed; kept.ready = false; kept.refusals = {rc::Refusal::reestimate_displacement};
            kept.candidate = rc::Candidate{std::string{}, std::string{}, m2e::FixedCompositeConditionV3{}, std::string{}, std::string{},
                m2e::FixedCompositeProfileBinding{render::DocumentRenderParameters{render::OutputRaster{render::DocumentRegionUm{0, 0, 0, 0}, 0, 0, 0},
                    no_camera, no_camera, a0::m2::StitchLayout::camera_a_left_camera_b_right, render::Resampling::bilinear}, std::nullopt, std::string{}, std::string{}},
                m2e::CreationCheckDetailsV3{}};
            CHECK(CandidateCheckEstimateHeld(kept) && !CandidateCheckVerified(kept));
            auto dropped = kept; dropped.candidate.reset();
            auto two = kept; two.refusals.push_back(rc::Refusal::tilt_exceeded);
            auto other = kept; other.refusals = {rc::Refusal::reestimate_not_verified};
            auto kept_undetermined = kept; kept_undetermined.verification.state = cr::RegistrationState::undetermined;
            auto kept_not_run = kept; kept_not_run.verification.performed = false;
            CHECK(!CandidateCheckEstimateHeld(dropped) && !CandidateCheckEstimateHeld(two) && !CandidateCheckEstimateHeld(other) &&
                !CandidateCheckEstimateHeld(kept_undetermined) && !CandidateCheckEstimateHeld(kept_not_run));
        }
        // too-few-points on the sample's estimate, told by the same counts: the blocks that were counted agree and the fine stage stopped on
        // its first measurement (a shortage); more than half of the blocks disagree, or the stop came on the second measurement (a doubt).
        const auto stopped = [](std::uint32_t u, std::uint32_t c, std::uint32_t a, std::uint32_t ca, std::uint32_t outer) {
            return [=](auto& t) {
                t.estimate = cr::RegistrationState::undetermined; t.estimate_reasons = {"too-few-points"};
                t.estimate_evidence.unique_blocks = u; t.estimate_evidence.consistent_blocks = c;
                t.estimate_evidence.anchor_blocks = a; t.estimate_evidence.consistent_anchor_blocks = ca;
                t.estimate_evidence.rival_anchor_support = 0; t.estimate_evidence.outer_iterations = outer;
            };
        };
        f = one(stopped(8, 3, 8, 3, 1));
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "too-few-points");
        f = one(stopped(8, 8, 8, 8, 1));
        CHECK(Is(f, FindingClass::unverified, "sample-estimate-undetermined") && f[0].reason == "too-few-points");
        f = one(stopped(8, 8, 8, 8, 2));
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "too-few-points");
        // The sample's counts that were never copied (EvidenceCounts as it starts): too-few-points is a doubt, so a lost copy falls to the
        // safe side.
        f = one([](auto& t) { t.estimate = cr::RegistrationState::undetermined; t.estimate_reasons = {"too-few-points"}; t.estimate_evidence = cr::EvidenceCounts{}; });
        CHECK(Is(f, FindingClass::rejected, "sample-estimate-doubtful") && f[0].reason == "too-few-points");
        f = one([](auto& t) { t.composed = false; t.threw = true; });
        CHECK(f.size() == 1 && f[0].code == "sample-failed" && f[0].klass == FindingClass::rejected);
        f = one([](auto& t) { t.composed = false; t.skip = m2e::FixedCompositeSkip::seam_outside_overlap; });
        CHECK(f.size() == 1 && f[0].code == "sample-skipped" && f[0].klass == FindingClass::rejected);
        f = one([](auto& t) { t.composed = false; t.out_of_memory = true; });
        CHECK(f.size() == 1 && f[0].code == "out-of-memory");
        f = one([](auto& t) { t.composed = false; });
        CHECK(f.size() == 1 && f[0].code == "sample-failed");

        // The gate, told by the codes of its own findings. A seam that could not be measured (state fail, cause unmeasurable) and a gate
        // that is undetermined are the two states that findings explain. Each code alone, then together, for both answers to Q1.
        struct GateRow {const char* symbol; FindingClass klass_reject; FindingClass klass_allow; const char* code;};
        const FindingClass R = FindingClass::rejected, U = FindingClass::unverified;
        const GateRow gate_rows[] = {
            {"nothing-measured", U, U, "gate-nothing-measured"},
            {"content-unmeasured", U, U, "gate-content-unmeasured"},
            {"dx-unmeasured", U, U, "gate-dx-unmeasured"},
            {"placement-unverified", U, U, "gate-placement-unverified"},
            {"gate-undetermined", R, R, "gate-undetermined"},
            {"unconfirmed-content", R, U, "gate-unconfirmed-content"},   // Q1: the only two codes that the owner's answer changes
            {"one-sided-content", R, U, "gate-one-sided-content"},
            {"transition-outside-band", R, R, "gate-transition-outside-band"},
            {"a-code-nobody-knows", R, R, "gate-unknown"},
        };
        const std::pair<gate::GateState, gate::GateCause> states[] = {{gate::GateState::fail, gate::GateCause::unmeasurable}, {gate::GateState::undetermined, gate::GateCause::none}};
        for (const auto& state_and_cause : states) {
            const auto state = state_and_cause.first;
            const auto cause = state_and_cause.second;
            for (const auto& row : gate_rows) {
                for (const auto policy : {SuspectContentPolicy::reject, SuspectContentPolicy::allow_with_warning}) {
                    f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; t.gate_findings = {row.symbol}; }, policy);
                    const auto expected = policy == SuspectContentPolicy::reject ? row.klass_reject : row.klass_allow;
                    if (!Is(f, expected, row.code)) std::cerr << "gate code: " << row.symbol << std::endl;
                    CHECK(Is(f, expected, row.code));
                    if (std::string(row.code) == "gate-unknown") CHECK(f[0].reason == row.symbol);
                }
            }
            // Together: one finding that is not confirmable decides the verdict; the others are still told one by one.
            for (const auto policy : {SuspectContentPolicy::reject, SuspectContentPolicy::allow_with_warning}) {
                f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; t.gate_findings = {"unconfirmed-content", "nothing-measured"}; }, policy);
                CHECK(f.size() == 2 && f[0].code == "gate-unconfirmed-content" && f[1].code == "gate-nothing-measured");
                CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) ==
                    (policy == SuspectContentPolicy::reject ? RecalibrationVerdict::unusable : RecalibrationVerdict::usable_unverified));
            }
            f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; t.gate_findings = {"nothing-measured", "dx-unmeasured", "placement-unverified"}; });
            CHECK(f.size() == 3 && std::all_of(f.begin(), f.end(), [](const RecalibrationFinding& x) { return x.klass == FindingClass::unverified; }) &&
                DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
            f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; t.gate_findings = {"nothing-measured", "transition-outside-band"}; });
            CHECK(DecideVerdict(f, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; t.gate_findings = {"nothing-measured", "nothing-measured"}; });   // a code is told once
            CHECK(Is(f, FindingClass::unverified, "gate-nothing-measured"));
            // A gate that is not `pass` and gives nothing to explain it is not trusted.
            f = one([&](auto& t) { t.gate = state; t.gate_cause = cause; });
            CHECK(Is(f, FindingClass::rejected, "gate-unknown"));
        }
        // A finding of the gate is not looked at when the gate passed or was not run (the state is the whole story there).
        f = one([](auto& t) { t.gate = gate::GateState::pass; t.gate_findings = {"unconfirmed-content"}; });
        CHECK(f.empty());
        // The default is the answer in force: Q1 is "reject" until the owner says otherwise (one constant, one place).
        CHECK(kRecalibrationSuspectContentPolicy == SuspectContentPolicy::reject);
        const RecalibrationJobRequest fresh_request;
        CHECK(fresh_request.suspect_content_policy == kRecalibrationSuspectContentPolicy);
        f = one([](auto& t) { t.gate = gate::GateState::fail; t.gate_cause = gate::GateCause::unmeasurable; t.gate_findings = {"one-sided-content"}; });
        CHECK(Is(f, kRecalibrationSuspectContentPolicy == SuspectContentPolicy::reject ? FindingClass::rejected : FindingClass::unverified, "gate-one-sided-content"));

        // A point near or over the line that a second measurement did not confirm, with both estimates verified: the seam could not be measured, and a person decides.
        {
            const char* line_unconfirmed = kGateLineUnconfirmedCode;
            RecalibrationSampleFacts u = s;
            u.candidate_check_verified = true;
            u.estimate = cr::RegistrationState::verified;
            u.gate = gate::GateState::fail;
            u.gate_cause = gate::GateCause::unmeasurable;
            u.gate_findings = {"unconfirmed-content", "content-unmeasured"};
            const auto offered = ClassifySample(u, kLimits);
            CHECK(offered.size() == 2 && offered[0].klass == FindingClass::unverified && offered[0].code == line_unconfirmed && offered[0].reason.empty() &&
                offered[1].klass == FindingClass::unverified && offered[1].code == "gate-content-unmeasured");
            CHECK(DecideVerdict(offered, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
            CHECK(RecalibrationUnverifiedKindOf(RecalibrationVerdict::usable_unverified, offered) == RecalibrationUnverifiedKind::unchecked);
            // Alone it is offered too; with the suspect-content policy open it keeps the older code.
            u.gate_findings = {"unconfirmed-content"};
            CHECK(Is(ClassifySample(u, kLimits), FindingClass::unverified, line_unconfirmed));
            CHECK(Is(ClassifySample(u, kLimits, SuspectContentPolicy::allow_with_warning, LineNotMetPolicy::allow_with_warning), FindingClass::unverified, "gate-unconfirmed-content"));
            // Each condition that is missing puts it back to rejected, and the verdict to unusable.
            const auto back = [&](const char* what, RecalibrationSampleFacts t, LineNotMetPolicy line_policy = LineNotMetPolicy::allow_with_warning) {
                const auto found = ClassifySample(t, kLimits, SuspectContentPolicy::reject, line_policy);
                const bool ok = Is(found, FindingClass::rejected, "gate-unconfirmed-content") &&
                    DecideVerdict(found, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable;
                if (!ok) std::cerr << "line unconfirmed: " << what << std::endl;
                CHECK(ok);
            };
            auto t = u; t.candidate_check_verified = false;
            back("the check on the new profile is not verified", t);
            t = u; t.estimate = cr::RegistrationState::undetermined; t.estimate_reasons = {"too-few-points"};
            {
                const auto found = ClassifySample(t, kLimits);
                CHECK(std::any_of(found.begin(), found.end(), [](const RecalibrationFinding& x) { return x.code == "gate-unconfirmed-content" && x.klass == FindingClass::rejected; }) &&
                    DecideVerdict(found, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            }
            t = u; t.estimate = cr::RegistrationState::out_of_envelope;
            {
                const auto found = ClassifySample(t, kLimits);
                CHECK(std::any_of(found.begin(), found.end(), [](const RecalibrationFinding& x) { return x.code == "gate-unconfirmed-content" && x.klass == FindingClass::rejected; }) &&
                    DecideVerdict(found, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            }
            back("the line policy rejects", u, LineNotMetPolicy::reject);
            t = u; t.gate = gate::GateState::undetermined; t.gate_cause = gate::GateCause::none;
            back("the gate is undetermined", t);
            // Content in one camera only is never offered by this route; it stays rejected beside the unconfirmed point.
            t = u; t.gate_findings = {"unconfirmed-content", "one-sided-content"};
            {
                const auto found = ClassifySample(t, kLimits);
                CHECK(found.size() == 2 && found[1].klass == FindingClass::rejected && found[1].code == "gate-one-sided-content" &&
                    DecideVerdict(found, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::unusable);
            }
            // A measured excess beside the unconfirmed point is still `gate-fail` (the gate's cause is not `unmeasurable`).
            t = u; t.gate_cause = gate::GateCause::displacement;
            CHECK(Is(ClassifySample(t, kLimits), FindingClass::rejected, "gate-fail"));
            // The function's own default asks for nothing: the old call keeps its old answer.
            CHECK(Is(std::vector<RecalibrationFinding>{ClassifyGateFinding("unconfirmed-content", SuspectContentPolicy::reject)}, FindingClass::rejected, "gate-unconfirmed-content"));
            CHECK(Is(std::vector<RecalibrationFinding>{ClassifyGateFinding("unconfirmed-content", SuspectContentPolicy::reject, true)}, FindingClass::unverified, line_unconfirmed));
            CHECK(Is(std::vector<RecalibrationFinding>{ClassifyGateFinding("one-sided-content", SuspectContentPolicy::reject, true)}, FindingClass::rejected, "gate-one-sided-content"));
        }
    }
    // The verdict, for each policy. Nothing without a candidate is usable; anything found wrong is not; only a doubt follows the policy.
    {
        const RecalibrationFinding doubt{FindingClass::unverified, "gate-nothing-measured", {}}, wrong{FindingClass::rejected, "gate-fail", {}}, none{FindingClass::no_candidate, "no-overlap", {}};
        for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm}) {
            CHECK(DecideVerdict({}, policy, true) == RecalibrationVerdict::usable);
            CHECK(DecideVerdict({}, policy, false) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({doubt}, policy, false) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({wrong}, policy, true) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({none}, policy, true) == RecalibrationVerdict::unusable);
            CHECK(DecideVerdict({doubt, wrong}, policy, true) == RecalibrationVerdict::unusable);
        }
        CHECK(DecideVerdict({doubt}, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
        CHECK(DecideVerdict({doubt, doubt}, UnverifiedPolicy::confirm_with_warning, true) == RecalibrationVerdict::usable_unverified);
        CHECK(DecideVerdict({doubt}, UnverifiedPolicy::refuse_to_confirm, true) == RecalibrationVerdict::unusable);
    }
    // The three decisions of the owner, in one place each.
    CHECK(kRecalibrationSeamPlacement == rc::SeamPlacement::band_center);
    CHECK(kRecalibrationRasterPlacement == rc::RasterPlacement::follow_camera_b);
    CHECK(kRecalibrationUnverifiedPolicy == UnverifiedPolicy::confirm_with_warning);
    const RecalibrationJobRequest fresh;
    CHECK(fresh.seam == kRecalibrationSeamPlacement && fresh.raster == kRecalibrationRasterPlacement && fresh.unverified_policy == kRecalibrationUnverifiedPolicy);
    CHECK(!fresh.live_view_stopped && fresh.sample_window == kRecalibrationSampleWindow);
}

// The three findings that a caller's mistake makes (the live view not stopped, the staging folder taken, the staging folder among the settings)
// are told to the person with two sentences, whichever screen asks: the development window and the camera program take their lines from
// RecalibrationDisplayLines. The job's own lines (above, in the callers) stay the sentences that tell a caller what to do.
void CheckNotStartedDisplay(const RecalibrationJobOutcome& o) {
    const auto shown = RecalibrationDisplayLines(o);
    CHECK(shown.lines.size() == 2 && shown.reasons_end == 2);
    CHECK(shown.lines.size() == 2 && shown.lines[0] == "この校正は使えません" &&
        shown.lines[1] == "校正を始められませんでした。技術担当へ知らせてください。前の校正のままです。");
    CHECK(shown.lines.size() == 2 && shown.lines[0] == RecalibrationVerdictLine(RecalibrationVerdict::unusable) && shown.lines[1] == RecalibrationNotStartedText());
    CHECK(o.screen_lines != shown.lines && AllPlain(shown.lines));
}

// ---- 2. Refusals that need no sample ----
void JobRefusals(const Pair& pair) {
    const auto settings = MakeSettings("settings-refusals");
    const auto before = Snapshot(settings);
    {   // The live view must be stopped: the job does not start, and makes nothing.
        auto r = Request(settings, pair, "staging-live", FakeComputation(Fake::ready));
        r.live_view_stopped = false;
        const auto o = RunRecalibrationJob(r);
        CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && !o.candidate && HasCode(o, "live-not-stopped") && !fs::exists(r.staging_folder));
        CHECK(Has(o.screen_lines.front(), "使えません") && HasLine(o.screen_lines, "ライブを止めて"));
        CheckNotStartedDisplay(o);
    }
    {   // A staging folder that exists is refused, and nothing in it is touched.
        auto r = Request(settings, pair, "staging-taken", FakeComputation(Fake::ready));
        fs::create_directories(r.staging_folder);
        { std::ofstream(r.staging_folder / "keep.txt") << "kept"; }
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "staging-exists") && ReadAll(r.staging_folder / "keep.txt") == "kept" && Snapshot(r.staging_folder).size() == 1);
        CheckNotStartedDisplay(o);
    }
    {   // A staging folder inside the settings folder (a record folder among the revisions would make the reader refuse the whole row of
        // revisions) is refused before anything is made; the bytes and the listing of the settings folder stay as they were.
        const auto revisions = settings / std::string(m2e::kFixedCompositeRevisionFolderName);
        const auto listing = Listing(settings);
        const struct {const char* name; fs::path staging;} inside[] = {
            {"directly in the settings folder", settings / "staging-inside"},
            {"in the folder of the revisions", revisions / "staging-inside"},
            {"in the revisions, by a path with a parent step", revisions / ".." / std::string(m2e::kFixedCompositeRevisionFolderName) / "staging-inside"},
        };
        for (const auto& c : inside) {
            auto r = Request(settings, pair, "unused", FakeComputation(Fake::ready));
            r.staging_folder = c.staging;
            const auto o = RunRecalibrationJob(r);
            if (!(!o.ready && !o.candidate && HasCode(o, "staging-in-settings"))) std::cerr << "not refused: " << c.name << std::endl;
            CHECK(!o.ready && !o.candidate && HasCode(o, "staging-in-settings") && OnlyClass(o, FindingClass::no_candidate));
            CHECK(!fs::exists(settings / "staging-inside") && !fs::exists(revisions / "staging-inside") && HasLine(o.screen_lines, "設定のフォルダの中にあります"));
            CHECK(Snapshot(settings) == before && Listing(settings) == listing && Active(settings).has_value());
            CheckNotStartedDisplay(o);
        }
        // A sibling whose name only starts the same way is not inside.
        auto sibling = Request(settings, pair, "staging-sibling", FakeComputation(Fake::no_overlap));
        sibling.staging_folder = settings.parent_path() / (settings.filename().string() + "-record");
        const auto s = RunRecalibrationJob(sibling);
        CHECK(!HasCode(s, "staging-in-settings") && HasCode(s, "no-overlap") && fs::exists(sibling.staging_folder / "recalibration-report.json"));
        // A computation that refused leaves no candidate, and the report still names the two cameras.
        { const auto text = ReadAll(sibling.staging_folder / "recalibration-report.json"); CameraFields(text, Tree(text)); CHECK(PlainRecord(text)); }
    }
    {   // No condition v3 in the settings: refused before the staging folder is made.
        const auto empty = NewFolder("settings-empty");
        auto r = Request(empty, pair, "staging-nov3", FakeComputation(Fake::ready));
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "no-v3-condition") && !fs::exists(r.staging_folder) && HasLine(o.screen_lines, "校正の元になる条件（v3）がありません"));
        // A condition of the older kind (a v1/v2 file beside the revisions) is the same: there is no v3 in force.
        const auto both = NewFolder("settings-both");
        CopyFolder(settings, both / "x");
        auto r2 = Request(both / "x", pair, "staging-nov3b", FakeComputation(Fake::ready));
        { std::ofstream(both / "x" / "wpd-fixed-composite-condition.json") << "{}"; }
        CHECK(HasCode(RunRecalibrationJob(r2), "no-v3-condition") && !fs::exists(r2.staging_folder));
    }
    {   // A hash that is not the file's.
        auto r = Request(settings, pair, "staging-hash", FakeComputation(Fake::ready));
        r.sha_a = std::string(64, 'a');
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "hash-mismatch") && fs::exists(r.staging_folder / "recalibration-report.json") && !fs::exists(r.staging_folder / "review"));
        // The job stopped before it had the second original's hash: the report still names the two cameras, and the value that is not known is empty.
        const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
        const auto report = Tree(text);
        CameraFields(text, report);
        CHECK(PlainRecord(text) && At(At(report, "originalSha256"), "CAM-A").string == std::string(64, 'a') && At(At(report, "originalSha256"), "CAM-B").string.empty());
    }
    {   // A file that is no JPEG, and a JPEG of the wrong size.
        const auto dir = NewFolder("bad-originals");
        ps::Frames bad{dir / "CAM-A" / "original.jpg", dir / "CAM-B" / "original.jpg", dir};
        fs::create_directories(dir / "CAM-A"); fs::create_directories(dir / "CAM-B");
        { std::ofstream(bad.a, std::ios::binary) << "this is not a jpeg"; }
        fs::copy_file(pair.frames.b, bad.b);
        auto r = Request(settings, pair, "staging-nojpeg", FakeComputation(Fake::ready));
        r.original_a = bad.a; r.original_b = bad.b;
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "decode-failed"));
        ps::WriteJpeg(bad.a, render::BgrImage{64, 48, std::vector<std::uint8_t>(64 * 48 * 3, 90)});
        auto r2 = Request(settings, pair, "staging-small", FakeComputation(Fake::ready));
        r2.original_a = bad.a; r2.original_b = bad.b;
        CHECK(HasCode(RunRecalibrationJob(r2), "size-mismatch"));
        auto r3 = Request(settings, pair, "staging-missing", FakeComputation(Fake::ready));
        r3.original_a = dir / "nothing.jpg";
        CHECK(HasCode(RunRecalibrationJob(r3), "decode-failed"));
    }
    {   // A staging folder whose parent is not there cannot be made: an outcome (job-failed), not an exception, and no path on the screen.
        auto r = Request(settings, pair, "unused", FakeComputation(Fake::ready));
        r.staging_folder = root / "no-such-parent" / "staging-orphan";
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && !o.candidate && HasCode(o, "job-failed") && AllPlain(o.screen_lines) && AllPlain(o.log_lines) && !fs::exists(root / "no-such-parent"));
    }
    {   // A stop asked for before the computation: nothing is computed.
        std::vector<std::string> ran;
        auto r = Request(settings, pair, "staging-stop", FakeComputation(Fake::ready, &ran));
        std::stop_source source; source.request_stop(); r.stop = source.get_token();
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "stopped") && ran.empty() && HasLine(o.screen_lines, "中止しました"));
    }
    // What the computation refuses is not offered, whatever the policy; the findings say which kind of refusal it was.
    {
        const struct {Fake mode; const char* name; FindingClass klass; const char* code;} cases[] = {
            {Fake::no_overlap, "staging-noov", FindingClass::no_candidate, "no-overlap"},
            {Fake::band_uncovered, "staging-band", FindingClass::no_candidate, "band-uncovered"},
            {Fake::range_collapsed, "staging-coll", FindingClass::no_candidate, "range-collapsed"},
            {Fake::displacement, "staging-disp", FindingClass::rejected, "reestimate-displacement"},
            {Fake::check_out_of_range, "staging-oor", FindingClass::rejected, "reestimate-not-verified"},
            {Fake::check_doubtful, "staging-dbt", FindingClass::rejected, "reestimate-doubtful"},
            {Fake::check_failed, "staging-fail", FindingClass::rejected, "reestimate-doubtful"},
        };
        for (const auto& c : cases) {
            for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm}) {
                auto r = Request(settings, pair, std::string(c.name) + (policy == UnverifiedPolicy::confirm_with_warning ? "-c" : "-r"), FakeComputation(c.mode));
                r.unverified_policy = policy;
                const auto o = RunRecalibrationJob(r);
                CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && !o.candidate && HasCode(o, c.code));
                CHECK(std::any_of(o.findings.begin(), o.findings.end(), [&](const RecalibrationFinding& f) { return f.code == c.code && f.klass == c.klass; }));
                CHECK(!fs::exists(r.staging_folder / "review") && !fs::exists(r.staging_folder / "candidate-revision.json") && fs::exists(r.staging_folder / "recalibration-report.json"));
                CHECK(o.screen_lines.front() == "この校正は使えません");
                // Not usable is not confirmable, even with the acknowledgement.
                const auto confirmed = ConfirmRecalibration(o, settings, kHash, {true});
                CHECK(!confirmed.written && confirmed.reason == "not-usable");
            }
        }
        {   // A check that was undetermined for a reason beyond "too few marks" says so, and is told apart from the checks that only lacked marks.
            auto d = Request(settings, pair, "staging-dbt-lines", FakeComputation(Fake::check_doubtful));
            const auto o = RunRecalibrationJob(d);
            CHECK(HasLine(o.screen_lines, "合っていない疑いが見つかりました") && HasLine(o.screen_lines, "一つの平面として合いませんでした") && !HasLine(o.screen_lines, "浮いて") && !HasLine(o.screen_lines, "確かな値になりませんでした") && !o.ready);
            CHECK(std::any_of(o.findings.begin(), o.findings.end(), [](const RecalibrationFinding& f) { return f.code == "reestimate-doubtful" && f.reason == "residual-shape"; }));
            CHECK(HasLine(o.log_lines, "recalibration_finding class=rejected code=reestimate-doubtful reason=residual-shape"));
            // The record of the run carries the state and the counts that the decision was made from.
            const auto report = Tree(ReadAll(d.staging_folder / "recalibration-report.json"));
            const auto& verification = At(report, "verification");
            CHECK(At(verification, "state").string == "undetermined" && At(verification, "inliers").kind == json::JsonKind::number && At(verification, "points").kind == json::JsonKind::number);
            CHECK(At(report, "verdict").string == "unusable" && !ConfirmRecalibration(o, settings, kHash, {true}).written);
        }
        auto r = Request(settings, pair, "staging-tilt", FakeComputation(Fake::tilt));
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "tilt-exceeded") && HasCode(o, "estimate-not-verified") && HasLine(o.screen_lines, "チャートでの校正が要ります"));
        // The estimator's own reason (a sheet that is not flat) is a symptom of the tilt here: the line says what comes first, and does not send
        // the person to the paper. The reason itself stays in the finding and in the record.
        CHECK(HasLine(o.screen_lines, "細かい合わせも確かな値になりませんでした") && !HasLine(o.screen_lines, "浮いている") && !HasLine(o.screen_lines, "机に直に"));
        CHECK(std::any_of(o.findings.begin(), o.findings.end(), [](const RecalibrationFinding& f) { return f.code == "estimate-not-verified" && f.reason == "residual-shape"; }));
        CHECK(HasLine(o.log_lines, "recalibration_finding class=no-candidate code=estimate-not-verified reason=residual-shape"));
    }
    {   // A failure inside the computation (also memory) is an outcome, not an exception; the text of the failure does not reach the screen.
        auto r = Request(settings, pair, "staging-throw", FakeComputation(Fake::throws));
        const auto o = RunRecalibrationJob(r);
        CHECK(!o.ready && HasCode(o, "job-failed") && AllPlain(o.screen_lines) && AllPlain(o.log_lines) && !HasLine(o.screen_lines, "secret") && !HasLine(o.log_lines, "secret"));
        auto r2 = Request(settings, pair, "staging-oom", FakeComputation(Fake::throws_memory));
        const auto m = RunRecalibrationJob(r2);
        CHECK(!m.ready && HasCode(m, "out-of-memory") && HasLine(m.screen_lines, "メモリが足りませんでした"));
    }
    {   // Mistakes of the caller are exceptions.
        auto r = Request(settings, pair, "staging-bad", FakeComputation(Fake::ready));
        auto no_hash = r; no_hash.hash = nullptr;
        auto bad_time = r; bad_time.measured_at_utc = "yesterday";
        auto no_path = r; no_path.staging_folder.clear();
        for (const auto* request : {&no_hash, &bad_time, &no_path}) {
            bool threw = false;
            try { (void)RunRecalibrationJob(*request); } catch (const std::invalid_argument&) { threw = true; }
            CHECK(threw);
        }
        CHECK(!fs::exists(r.staging_folder));
    }
    // None of the above wrote into the settings folder.
    CHECK(Snapshot(settings) == before);
}

// ---- The pair on the mat alone: the grid of each camera is measured first, and a refusal of either ends the job ----
// A stand-in for the grid measurement. It notes what it was given (the camera's alias, the first pixel of the picture, the matrix of the projection that came with
// it) and answers with a reading of its own for each camera, or with a refusal.
struct GridCalls {
    std::vector<std::string> aliases;
    std::vector<int> first_pixel;
    std::vector<double> projection_shift;
    // The mat path of the computation: what it was given (the first pixel of each picture of the pair with the drawing, the pair's identity, the readings and the
    // bottom edge of the root revision's raster), and the proposal that it answers with (a default one has no refusal and no candidate).
    std::vector<std::array<int, 2>> propose_pixels;
    std::vector<std::string> propose_pair_ids;
    std::vector<std::array<rc::MatGridReading, 2>> propose_readings;
    std::vector<std::int64_t> propose_roots;
    std::vector<std::array<std::string, 2>> propose_mat_sha;
    rc::Proposal answer;
    std::function<rc::Proposal(const rc::Inputs&)> make_answer;   // when set, the answer is made from the inputs it is given
    std::function<void(std::size_t, rc::MatGridReading&)> edit_reading;   // when set, each camera's reading of the mat is changed by it
};
rc::MatGridReading ReadingOf(std::size_t camera, const std::string& refusal = {}) {
    const double d = static_cast<double>(camera) + 1.0;
    rc::MatGridReading r;
    r.measured = refusal.empty();
    r.refusal = refusal;
    if (r.measured) r.lattice_to_plane = {0.0101 * d, 0.00031 * d, -0.2127 * d, -0.00027 * d, 0.0099 * d, -0.1043 * d, 0.000001 * d, -0.0000007 * d, 1.0};
    r.tilt_deg_by_method = {1.25 * d, 1.3 * d, 1.21 * d};
    r.tilt_deg = 1.25 * d;
    r.method_spread_deg = 0.0937 * d;
    r.fit = rc::ProfileFit{0.41 * d, 1.73 * d, static_cast<unsigned>(2000 + camera)};
    r.visible_fraction = 0.35 * d;
    r.lines = {static_cast<unsigned>(21 + camera), static_cast<unsigned>(17 + camera)};
    r.settle_step_px = 0.0123 * d;
    for (int k = 0; k < 5 + static_cast<int>(camera); ++k) r.nodes.push_back(rc::mat::IntersectionNode{k - 2, 3 * k - 1, rc::mat::Point{0.01 * k * d - 0.07, -0.02 * k * d + 0.031}});
    return r;
}
// `refusals[c]` is the code that camera c's measurement refuses with; empty: it measures. `stop` (when given) is asked to stop at the first measurement.
RecalibrationComputation GridComputation(Fake mode, GridCalls& calls, std::array<std::string, 2> refusals = {}, std::vector<std::string>* stages = nullptr, std::stop_source* stop = nullptr) {
    auto c = FakeComputation(mode, stages);
    c.measure_grid = [&calls, refusals, stop](const render::BgrImage& picture, std::string_view alias, const render::CameraProjection& projection) {
        const std::size_t camera = alias == "CAM-A" ? 0 : 1;
        calls.aliases.emplace_back(alias);
        calls.first_pixel.push_back(picture.bgr.empty() ? -1 : static_cast<int>(picture.bgr[0]));
        calls.projection_shift.push_back(projection.document_to_image[2]);
        if (stop) stop->request_stop();
        auto reading = ReadingOf(camera, refusals[camera]);
        if (calls.edit_reading) calls.edit_reading(camera, reading);
        return reading;
    };
    c.propose_from_mat = [&calls](const rc::Inputs& in, const std::array<rc::MatGridReading, 2>& readings, const std::array<std::string, 2>& mat_sha, std::int64_t root_bottom_um) {
        calls.propose_mat_sha.push_back(mat_sha);
        calls.propose_pixels.push_back({in.camera_a ? static_cast<int>(in.camera_a->bgr[0]) : -1, in.camera_b ? static_cast<int>(in.camera_b->bgr[0]) : -1});
        calls.propose_pair_ids.push_back(in.pair_id);
        calls.propose_readings.push_back(readings);
        calls.propose_roots.push_back(root_bottom_um);
        return calls.make_answer ? calls.make_answer(in) : calls.answer;
    };
    return c;
}
// A pair of pictures on the mat alone: not the pictures of the pair with the drawing, so that a measurement can tell which pair it was given.
Pair MakeMatOnlyPair(const std::string& name) {
    const auto dir = NewFolder(name);
    Pair mat;
    mat.frames = ps::WriteFrames(dir, ps::Flat(60), ps::Flat(200));
    return mat;
}
RecalibrationJobRequest MatRequest(const fs::path& settings, const Pair& pair, const Pair& mat, const std::string& staging, RecalibrationComputation computation) {
    auto r = Request(settings, pair, staging, std::move(computation));
    RecalibrationMatPair m;
    m.original_a = mat.frames.a; m.original_b = mat.frames.b;
    m.pair_id = "pair-0007"; m.measured_at_utc = "2000-01-01T00:00:05Z";
    r.mat_pair = std::move(m);
    return r;
}
void MatPairFirst(const Pair& pair) {
    const auto mat = MakeMatOnlyPair("mat-only-pair");
    const auto settings = MakeSettings("settings-mat-pair");
    const auto before = Snapshot(settings);
    const auto number = [](const json::JsonValue& v) { return std::stod(v.string); };
    {   // Both cameras are measured, from the pair on the mat (not the pair with the drawing), each with its own projection; the job ends there, with the
        // readings in the record and nothing offered.
        GridCalls calls;
        std::vector<std::string> ran;
        const auto r = MatRequest(settings, pair, mat, "staging-mat-ok", GridComputation(Fake::ready, calls, {}, &ran));
        const auto o = RunRecalibrationJob(r);
        CHECK(o.findings.size() == 1 && o.findings[0].klass == FindingClass::rejected && o.findings[0].code == "profile-invalid" && o.findings[0].reason.empty());
        CHECK(!o.ready && !o.candidate && o.verdict == RecalibrationVerdict::unusable && ran.empty());
        // The mat path is given the two readings as they were measured, the pair with the drawing (not the pair on the mat), and the bottom edge of the root revision.
        CHECK(calls.propose_pixels.size() == 1 && calls.propose_pair_ids == std::vector<std::string>({"pair-0042"}) && calls.propose_roots.size() == 1);
        CHECK(calls.propose_mat_sha.size() == 1 && calls.propose_mat_sha[0][0] == HashOf(ReadAll(mat.frames.a)) && calls.propose_mat_sha[0][1] == HashOf(ReadAll(mat.frames.b)));
        if (calls.propose_pixels.size() == 1) CHECK(std::abs(calls.propose_pixels[0][0] - 128) <= 3 && std::abs(calls.propose_pixels[0][1] - 131) <= 3);
        if (calls.propose_roots.size() == 1) CHECK(calls.propose_roots[0] == Active(settings)->condition.raster.region_um.bottom);
        if (calls.propose_readings.size() == 1)
            for (std::size_t c = 0; c < 2; ++c) CHECK(calls.propose_readings[0][c].lattice_to_plane == ReadingOf(c).lattice_to_plane && calls.propose_readings[0][c].nodes.size() == ReadingOf(c).nodes.size());
        CHECK(calls.aliases == std::vector<std::string>({"CAM-A", "CAM-B"}) && calls.first_pixel.size() == 2);
        if (calls.first_pixel.size() == 2) CHECK(std::abs(calls.first_pixel[0] - 60) <= 3 && std::abs(calls.first_pixel[1] - 200) <= 3);
        if (calls.projection_shift.size() == 2) CHECK(calls.projection_shift[0] != calls.projection_shift[1] && std::abs(calls.projection_shift[0] - 100) < 1e-6 && std::abs(calls.projection_shift[1] + 5660) < 1e-6);
        CHECK(o.mat_grid.has_value());
        if (o.mat_grid) {
            for (std::size_t c = 0; c < 2; ++c) {
                const auto want = ReadingOf(c);
                const auto& got = o.mat_grid->reading[c];
                CHECK(got.measured && got.lattice_to_plane == want.lattice_to_plane && got.fit.points == want.fit.points && got.nodes.size() == want.nodes.size());
            }
            CHECK(o.mat_grid->original_sha256[0] == HashOf(ReadAll(mat.frames.a)) && o.mat_grid->original_sha256[1] == HashOf(ReadAll(mat.frames.b)));
            CHECK(o.mat_grid->pair_id == "pair-0007" && o.mat_grid->measured_at_utc == "2000-01-01T00:00:05Z");
        }
        CHECK(HasLine(o.log_lines, "recalibration_mat_grid camera=a measured=1 refusal=-") && HasLine(o.log_lines, "recalibration_mat_grid camera=b measured=1 refusal=-"));
        CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && Snapshot(settings) == before);
        // The record: the two cameras' readings, the photographs' hashes, and the identity and time; the pair with the drawing's hashes are its own.
        CHECK(Snapshot(r.staging_folder).size() == 1);
        const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
        const auto report = Tree(text);
        CHECK(PlainRecord(text) && At(At(report, "originalSha256"), "CAM-A").string == HashOf(ReadAll(pair.frames.a)) && At(At(report, "originalSha256"), "CAM-B").string == HashOf(ReadAll(pair.frames.b)));
        const auto& grid = At(report, "matGrid");
        CHECK(At(grid, "pairId").string == "pair-0007" && At(grid, "measuredAtUtc").string == "2000-01-01T00:00:05Z");
        CHECK(At(At(grid, "originalSha256"), "CAM-A").string == HashOf(ReadAll(mat.frames.a)) && At(At(grid, "originalSha256"), "CAM-B").string == HashOf(ReadAll(mat.frames.b)));
        for (std::size_t c = 0; c < 2; ++c) {
            const auto& entry = At(At(grid, "cameras"), c ? "CAM-B" : "CAM-A");
            const auto want = ReadingOf(c);
            CHECK(At(entry, "measured").boolean && At(entry, "refusal").string.empty() && At(entry, "latticeToPlane").array.size() == 9);
            bool same = At(entry, "latticeToPlane").array.size() == 9;
            for (std::size_t i = 0; same && i < 9; ++i) same = number(At(entry, "latticeToPlane").array[i]) == want.lattice_to_plane[i];
            CHECK(same);
            CHECK(number(At(entry, "tiltDeg")) == want.tilt_deg && number(At(entry, "methodSpreadDeg")) == want.method_spread_deg && number(At(entry, "fitPoints")) == want.fit.points);
            CHECK(number(At(entry, "nodes")) == static_cast<double>(want.nodes.size()) && At(entry, "tiltDegByMethod").array.size() == 3 && At(entry, "lines").array.size() == 2);
        }
    }
    {   // The identity and the time of the pair on the mat may be left out.
        GridCalls calls;
        auto r = MatRequest(settings, pair, mat, "staging-mat-bare", GridComputation(Fake::ready, calls));
        r.mat_pair->pair_id.clear(); r.mat_pair->measured_at_utc.clear();
        const auto o = RunRecalibrationJob(r);
        CHECK(o.findings.size() == 1 && o.findings[0].code == "profile-invalid" && calls.aliases.size() == 2);
        const auto report = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
        CHECK(At(At(report, "matGrid"), "pairId").string.empty() && At(At(report, "matGrid"), "measuredAtUtc").string.empty());
    }
    {   // No measurement given (the entrance that has none): the job stops with its own code, makes no computation, and the report has no `matGrid`.
        std::vector<std::string> ran;
        const auto r = MatRequest(settings, pair, mat, "staging-mat-unavailable", FakeComputation(Fake::ready, &ran));
        const auto o = RunRecalibrationJob(r);
        CHECK(o.findings.size() == 1 && o.findings[0].klass == FindingClass::no_candidate && o.findings[0].code == "mat-grid-unavailable");
        CHECK(!o.ready && !o.candidate && ran.empty() && !o.mat_grid.has_value() && AllPlain(o.log_lines) && AllPlain(o.screen_lines));
        const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
        CHECK(!Has(text, "matGrid") && PlainRecord(text) && Snapshot(settings) == before);
    }
    {   // A camera whose grid was refused, whatever the reason, ends the job: one finding for each refused camera with the measurement's own code as its reason,
        // no stage after the grid is called, and the evidence of both cameras is in the record (the refused one's too).
        int serial = 0;
        for (const std::string code : {"methods-disagree", "fit-failed", "view-too-small", "too-few-lines", "residual-too-large"}) {
            for (const int which : {0, 1, 2}) {   // camera A, camera B, both
                std::array<std::string, 2> refusals{};
                if (which != 1) refusals[0] = code;
                if (which != 0) refusals[1] = code;
                GridCalls calls;
                std::vector<std::string> ran;
                const auto r = MatRequest(settings, pair, mat, "staging-mat-refused-" + std::to_string(serial++), GridComputation(Fake::ready, calls, refusals, &ran));
                const auto o = RunRecalibrationJob(r);
                const std::size_t refused = which == 2 ? 2 : 1;
                bool each = o.findings.size() == refused;
                for (const auto& f : o.findings) each = each && f.klass == FindingClass::rejected && f.code == "mat-grid-not-measured" && f.reason == code;
                CHECK(each);
                CHECK(!HasCode(o, "mat-check-not-run") && !o.ready && !o.candidate && o.verdict == RecalibrationVerdict::unusable && ran.empty());
                CHECK(calls.aliases.size() == 2 && o.mat_grid.has_value());
                CHECK(Snapshot(settings) == before && AllPlain(o.log_lines) && AllPlain(o.screen_lines));
                const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
                const auto report = Tree(text);
                CHECK(PlainRecord(text) && Has(text, "\"matGrid\":"));
                for (std::size_t c = 0; c < 2; ++c) {
                    const bool is_refused = !refusals[c].empty();
                    const auto& entry = At(At(At(report, "matGrid"), "cameras"), c ? "CAM-B" : "CAM-A");
                    CHECK(At(entry, "measured").boolean == !is_refused && At(entry, "refusal").string == refusals[c]);
                    CHECK((At(entry, "latticeToPlane").kind == json::JsonKind::null_value) == is_refused);
                    CHECK(number(At(entry, "nodes")) == static_cast<double>(ReadingOf(c).nodes.size()) && number(At(entry, "tiltDeg")) == ReadingOf(c).tilt_deg);
                    if (o.mat_grid) CHECK(o.mat_grid->reading[c].measured == !is_refused && o.mat_grid->reading[c].refusal == refusals[c]);
                }
            }
        }
    }
    {   // The pair on the mat that cannot be used: a hash that is not the file's, a file that is no JPEG, a file that is not there, a picture of the wrong size.
        const auto dir = NewFolder("bad-mat-originals");
        const auto bad_a = dir / "CAM-A" / "original.jpg";
        fs::create_directories(dir / "CAM-A");
        const struct {const char* name; const char* code;} cases[] = {
            {"hash", "mat-pair-hash-mismatch"}, {"not-jpeg", "mat-pair-decode-failed"}, {"missing", "mat-pair-decode-failed"}, {"small", "mat-pair-size-mismatch"}};
        for (const auto& c : cases) {
            GridCalls calls;
            std::vector<std::string> ran;
            auto r = MatRequest(settings, pair, mat, std::string("staging-mat-bad-") + c.name, GridComputation(Fake::ready, calls, {}, &ran));
            const std::string name = c.name;
            if (name == "hash") r.mat_pair->sha_b = std::string(64, 'a');
            else if (name == "not-jpeg") { { std::ofstream(bad_a, std::ios::binary) << "this is not a jpeg"; } r.mat_pair->original_a = bad_a; }
            else if (name == "missing") r.mat_pair->original_a = dir / "nothing.jpg";
            else { ps::WriteJpeg(bad_a, render::BgrImage{64, 48, std::vector<std::uint8_t>(64 * 48 * 3, 90)}); r.mat_pair->original_a = bad_a; }
            const auto o = RunRecalibrationJob(r);
            CHECK(o.findings.size() == 1 && o.findings[0].klass == FindingClass::no_candidate && o.findings[0].code == c.code);
            CHECK(!o.ready && !o.candidate && calls.aliases.empty() && ran.empty() && !o.mat_grid.has_value());
            CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && fs::exists(r.staging_folder / "recalibration-report.json") && Snapshot(settings) == before);
        }
    }
    {   // A stop asked for before the measurement, and during it: nothing is measured, or the measurement that began is the last; either way the job says "stopped"
        // and keeps no reading.
        std::stop_source before_source;
        before_source.request_stop();
        GridCalls none;
        auto r = MatRequest(settings, pair, mat, "staging-mat-stop-before", GridComputation(Fake::ready, none));
        r.stop = before_source.get_token();
        const auto o = RunRecalibrationJob(r);
        CHECK(o.findings.size() == 1 && o.findings[0].code == "stopped" && none.aliases.empty() && !o.mat_grid.has_value() && !o.ready);
        std::stop_source during_source;
        GridCalls one;
        auto r2 = MatRequest(settings, pair, mat, "staging-mat-stop-during", GridComputation(Fake::ready, one, {}, nullptr, &during_source));
        r2.stop = during_source.get_token();
        const auto o2 = RunRecalibrationJob(r2);
        CHECK(o2.findings.size() == 1 && o2.findings[0].code == "stopped" && one.aliases.size() == 1 && !o2.mat_grid.has_value() && !o2.ready);
    }
    {   // What the mat path answers with is what the job says: a refusal of the path is rejected with the lower-level code as its reason, one of the other
        // computation keeps its own class, and none of them leaves a candidate.
        const struct {rc::Refusal refusal; const char* reason; FindingClass klass; const char* code;} cases[] = {
            {rc::Refusal::mat_refused, "mat-turn-differs", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::mat_refused, "mat-turn-undecided", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::mat_refused, "mat-paper-shift-over-line", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::mat_refused, "mat-paper-shift-doubtful", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::mat_refused, "mat-paper-shift-not-measured", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::mat_refused, "mat-alignment-spread-over-line", FindingClass::rejected, "mat-refused"},
            {rc::Refusal::no_overlap, "insufficient-tiles", FindingClass::no_candidate, "no-overlap"},
        };
        int serial = 0;
        for (const auto& c : cases) {
            GridCalls calls;
            calls.answer.refusals = {c.refusal};
            calls.answer.refusal_reason[c.refusal] = c.reason;
            const auto r = MatRequest(settings, pair, mat, "staging-mat-answer-" + std::to_string(serial++), GridComputation(Fake::ready, calls));
            const auto o = RunRecalibrationJob(r);
            CHECK(o.findings.size() == 1 && o.findings[0].klass == c.klass && o.findings[0].code == c.code && o.findings[0].reason == c.reason);
            CHECK(!o.ready && !o.candidate && o.verdict == RecalibrationVerdict::unusable && calls.propose_readings.size() == 1);
            CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && Snapshot(r.staging_folder).size() == 1);
        }
        // The pair with the drawing is checked as before, after the measurement: the two cameras of the mat pair were measured, and the mat path is not called.
        GridCalls calls;
        auto r = MatRequest(settings, pair, mat, "staging-mat-drawing-hash", GridComputation(Fake::ready, calls));
        r.sha_a = std::string(64, 'a');
        const auto o = RunRecalibrationJob(r);
        CHECK(o.findings.size() == 1 && o.findings[0].code == "hash-mismatch" && calls.aliases.size() == 2 && calls.propose_readings.empty() && o.mat_grid.has_value());
    }
    {   // A candidate of the mat path that its own check passed (ready) is offered as it stands, and one whose paper's shift could not be measured is offered with the
        // finding that says so. A candidate whose check could not be made for want of marks alone is offered as unchecked, as the proposal gave it (not rebuilt from a pose), when the paper's shift was measured.
        // A check that was not made when the paper's shift was not measured either is offered too (#470: a calibration is not stopped for want of marks on the paper),
        // with the finding that says that nothing on the paper confirmed the numbering. A proposal that carries no candidate is not offered.
        const auto make = [](const rc::Inputs& in) {
            const auto parent = RigProfileV2::Parse(in.profile_bytes).ValidateCalibrationForEvaluation(in.active.raster, render::Resampling::bilinear);
            auto p = rc::ProposeFromPose(in, PoseForShift(parent.camera_b, 30.0), rc::ProfileFit{0.1, 0.3, 50}, kRecord);
            p.wide_performed = true;
            p.mat = rc::MatReport{};
            return p;
        };
        const auto shift_of = [](rc::PaperShiftState state, const char* reason) { rc::PaperShift s; s.state = state; s.reason = reason; return s; };
        struct Case {const char* name; std::function<void(rc::Proposal&)> edit; bool candidate; std::vector<std::pair<FindingClass, std::string>> findings;};
        const std::vector<Case> cases{
            {"checked", [&](rc::Proposal& p) { p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); }, true, {}},
            {"shift not measured", [&](rc::Proposal& p) { p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
                p.mat->paper_shift = shift_of(rc::PaperShiftState::not_measured, "too-few-points"); }, true, {{FindingClass::unverified, "paper-shift-not-measured"}}},
            {"not checked for want of marks", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"too-few-points"}; p.verification.evidence = StoppedFirstNothingCounted();
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); }, true, {{FindingClass::unverified, "reestimate-not-verified"}}},
            {"not checked and shift not measured", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"too-few-points"}; p.verification.evidence = StoppedFirstNothingCounted();
                p.mat->paper_shift = shift_of(rc::PaperShiftState::not_measured, "too-few-points"); }, true,
                {{FindingClass::unverified, "reestimate-not-verified"}, {FindingClass::unverified, "paper-shift-not-measured"}, {FindingClass::unverified, "numbering-not-confirmed"}}},
            {"refused for want of any check", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::mat_refused}; p.refusal_reason[rc::Refusal::mat_refused] = "mat-paper-shift-not-measured";
                p.candidate.reset(); p.verification.performed = true; p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"too-few-points"};
                p.verification.evidence = StoppedFirstNothingCounted(); p.mat->paper_shift = shift_of(rc::PaperShiftState::not_measured, "too-few-points"); }, false,
                {{FindingClass::rejected, "mat-refused"}}},
            {"doubt", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.candidate.reset(); p.verification.performed = true;
                p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"residual-shape"}; p.verification.evidence = StoppedFirstNothingCounted(); },
                false, {{FindingClass::rejected, "reestimate-doubtful"}}},
            // #470: a check that looked wrong keeps its candidate, and the job offers it with the finding (its policy for a finding of that kind).
            {"doubt, candidate kept", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"residual-shape"}; p.verification.evidence = StoppedFirstNothingCounted();
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); }, true, {{FindingClass::unverified, "reestimate-doubtful"}}},
            // #470: the check found the pose out of range on a candidate that the path kept: it has its own code (not the one of a check that could not be made),
            // and with the paper's shift left out, nothing on the paper confirms the numbering either.
            {"out of range, candidate kept", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::out_of_envelope; p.verification.reasons = {"pose-out-of-range"};
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); }, true, {{FindingClass::unverified, "reestimate-out-of-range"}}},
            {"out of range, shift left out", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::out_of_envelope; p.verification.reasons = {"pose-out-of-range"};
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); p.mat->paper_shift_left_out = rc::mat::Refusal::paper_shift_over_line; }, true,
                {{FindingClass::unverified, "reestimate-out-of-range"}, {FindingClass::unverified, "paper-shift-left-out"}, {FindingClass::unverified, "numbering-not-confirmed"}}},
            {"out of range, no candidate", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_not_verified}; p.candidate.reset(); p.verification.performed = true;
                p.verification.state = cr::RegistrationState::out_of_envelope; p.verification.reasons = {"pose-out-of-range"}; }, false,
                {{FindingClass::rejected, "reestimate-not-verified"}}},
            // #470: the numbering was moved by whole cells on the paper's word: offered, and never as confirmed.
            {"numbering moved", [&](rc::Proposal& p) { p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); p.mat->numbering_moved_cells = std::array<int, 2>{-1, 5}; }, true,
                {{FindingClass::unverified, "numbering-moved"}}},
            {"seam still moves", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_displacement}; p.candidate.reset(); p.verification.performed = true; }, false,
                {{FindingClass::rejected, "reestimate-displacement"}}},
            // #468: a candidate that the computation kept is offered with the finding, for the person to decide.
            {"seam still moves, candidate kept", [&](rc::Proposal& p) { p.refusals = {rc::Refusal::reestimate_displacement}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::verified; p.verification.seam_displacement_px = 4.7;
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); }, true, {{FindingClass::unverified, "reestimate-displacement"}}},
            {"right edge not confirmed", [&](rc::Proposal& p) { p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, ""); p.mat->right_edge_looked = true;
                p.mat->right_edge.findings = {rc::mat::Finding{rc::mat::Refusal::right_edge_too_few_nodes, -1}}; }, true,
                {{FindingClass::unverified, "right-edge-not-confirmed"}}},
        };
        int serial = 0;
        for (const auto& c : cases) {
            for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm}) {
                GridCalls calls;
                calls.make_answer = [&](const rc::Inputs& in) { auto p = make(in); c.edit(p); return p; };
                auto r = MatRequest(settings, pair, mat, "staging-mat-check-" + std::to_string(serial++) +
                    (policy == UnverifiedPolicy::confirm_with_warning ? "c" : "r"), GridComputation(Fake::ready, calls));
                r.unverified_policy = policy;
                const auto o = RunRecalibrationJob(r);
                // The mat path's own findings come first; whatever the sample of a flat pair adds comes after (gate, estimate), so only the ones of the path are compared.
                std::vector<std::pair<FindingClass, std::string>> own;
                for (const auto& f : o.findings)
                    if (f.code == "reestimate-not-verified" || f.code == "reestimate-doubtful" || f.code == "reestimate-displacement" || f.code == "paper-shift-not-measured" || f.code == "right-edge-not-confirmed" || f.code == "mat-refused" || f.code == "profile-invalid" || f.code == "mat-check-not-run" ||
                        f.code == "numbering-not-confirmed" || f.code == "reestimate-out-of-range" || f.code == "paper-shift-left-out" || f.code == "numbering-moved")
                        own.emplace_back(f.klass, f.code);
                if (own != c.findings) std::cerr << "case: " << c.name << std::endl;
                CHECK(own == c.findings);
                if (std::string(c.name) == "refused for want of any check")
                    CHECK(o.findings.front().reason == "mat-paper-shift-not-measured" && !o.ready && o.verdict == RecalibrationVerdict::unusable);
                if (std::string(c.name) == "not checked and shift not measured" || std::string(c.name) == "doubt, candidate kept" || std::string(c.name) == "numbering moved" ||
                    std::string(c.name) == "out of range, candidate kept" || std::string(c.name) == "out of range, shift left out")
                    CHECK(o.verdict != RecalibrationVerdict::usable);   // offered, and never as confirmed
                // The reason of a numbering that nothing confirms: empty for a want of marks, "not-agreed" when the check was made and did not hold.
                for (const auto& f : o.findings) {
                    if (f.code == "numbering-not-confirmed")
                        CHECK(f.reason == (std::string(c.name) == "out of range, shift left out" ? "not-agreed" : ""));
                    if (f.code == "numbering-moved") {
                        CHECK(f.reason == "5");
                        CHECK(std::any_of(o.log_lines.begin(), o.log_lines.end(), [](const std::string& line) { return line.rfind("recalibration_mat_numbering_moved cells=-1,5", 0) == 0; }));
                        const auto tree = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
                        const auto& moved = At(At(At(tree, "matPath"), "paperShift"), "numberingMovedCells");
                        CHECK(moved.kind == json::JsonKind::array && moved.array.size() == 2);
                    }
                }
                CHECK(o.candidate.has_value() == c.candidate);
                CHECK(!HasCode(o, "mat-check-not-run") && !HasCode(o, "profile-invalid"));
                if (!c.candidate) CHECK(!o.ready && o.verdict == RecalibrationVerdict::unusable && Snapshot(r.staging_folder).size() == 1);
                else CHECK(fs::exists(r.staging_folder / "candidate-profile.json") && fs::exists(r.staging_folder / "candidate-revision.json") && fs::exists(r.staging_folder / "estimate-record.json"));
                if (std::string(c.name) == "not checked for want of marks" && policy == UnverifiedPolicy::refuse_to_confirm) CHECK(!o.ready);
                // The report says what the path did.
                const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
                const auto report = Tree(text);
                CHECK(PlainRecord(text) && At(report, "matPath").kind == json::JsonKind::object && At(At(report, "matPath"), "rightEdge").kind == json::JsonKind::object &&
                    At(At(report, "matPath"), "numbering").kind == json::JsonKind::object && At(At(At(report, "matPath"), "lines"), "tilt").array.size() == 2);
                CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && Snapshot(settings) == before);
            }
        }
        // #470: what the job says of a candidate that the path offered past a softened line. A grid whose three ways of measuring the tilt differ by more than
        // usual, a grid whose points lie further off the fitted lattice than usual, and a candidate made with the registration's ranges held to a share: each is
        // offered with its own finding (class unverified, the number in the reason) and never as confirmed. A reading at the usual values adds none of them.
        {
            struct Softened { const char* name; double spread_deg, rms_px, share; const char* code; const char* reason; };
            const std::vector<Softened> softened{
                {"usual", 0.1, 0.5, 1.0, "", ""},
                {"methods differ", 0.42, 0.5, 1.0, "mat-grid-methods-differ", "0.42"},
                {"fit loose", 0.1, 0.95, 1.0, "mat-grid-fit-loose", "0.95"},
                {"range narrowed", 0.1, 0.5, 0.35, "alignment-range-narrowed", "35"},
            };
            for (const auto& c : softened) {
                GridCalls calls;
                calls.edit_reading = [&](std::size_t camera, rc::MatGridReading& reading) {
                    // Camera A reads as usual; camera B carries the case's values (the job takes the larger of the two).
                    reading.method_spread_deg = camera == 1 ? c.spread_deg : 0.05;
                    reading.fit.rms_px = camera == 1 ? c.rms_px : 0.4;
                };
                calls.make_answer = [&](const rc::Inputs& in) {
                    auto p = make(in);
                    p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified;
                    p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, "");
                    p.alignment_range_share = c.share;
                    return p;
                };
                const auto r = MatRequest(settings, pair, mat, "staging-mat-softened-" + std::to_string(serial++), GridComputation(Fake::ready, calls));
                const auto o = RunRecalibrationJob(r);
                std::vector<std::string> said;
                for (const auto& f : o.findings)
                    if (f.code == "mat-grid-methods-differ" || f.code == "mat-grid-fit-loose" || f.code == "alignment-range-narrowed") {
                        said.push_back(f.code);
                        CHECK(f.klass == FindingClass::unverified && f.reason == c.reason);
                    }
                if (said != (std::string(c.code).empty() ? std::vector<std::string>{} : std::vector<std::string>{c.code})) std::cerr << "softened case: " << c.name << std::endl;
                CHECK(said == (std::string(c.code).empty() ? std::vector<std::string>{} : std::vector<std::string>{c.code}));
                CHECK(o.candidate.has_value());
                if (!std::string(c.code).empty()) CHECK(o.verdict != RecalibrationVerdict::usable && o.verdict != RecalibrationVerdict::unusable);
                const bool range_line = std::any_of(o.log_lines.begin(), o.log_lines.end(), [](const std::string& line) { return line.rfind("recalibration_alignment_range share=0.35 candidate=1", 0) == 0; });
                CHECK(range_line == (c.share < 1.0));
                CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines));
            }
        }
        // The three lines of the mat path offered (the owner, 2026-12-27): a candidate that the computation made past a line (MatReport::over_line) is
        // offered with one finding for each line (class unverified, the state or the number in the reason) and never as confirmed, also when its own
        // check came out verified. A right edge that was measured and is past its line is not said to be "not confirmed" as well.
        {
            using MatRefusal = rc::mat::Refusal;
            struct Over { const char* name; std::vector<rc::mat::Finding> over; double bottom_cut_mm, right_edge_mm; bool ready; std::vector<std::pair<std::string, std::string>> said; };
            const std::vector<Over> overs{
                {"inside every line", {}, 12.0, 1.0, true, {}},
                {"tilt exceeded", {{MatRefusal::tilt_exceeded, 0}}, 0.0, 0.0, true, {{"tilt-over-line", "exceeded"}}},
                {"tilt on the boundary, both cameras", {{MatRefusal::tilt_boundary, 0}, {MatRefusal::tilt_boundary, 1}}, 0.0, 0.0, true, {{"tilt-over-line", "boundary"}}},
                {"tilt exceeded and on the boundary", {{MatRefusal::tilt_boundary, 0}, {MatRefusal::tilt_exceeded, 1}}, 0.0, 0.0, true,
                    {{"tilt-over-line", "exceeded"}, {"tilt-over-line", "boundary"}}},
                {"bottom cut", {{MatRefusal::bottom_cut_exceeded, -1}}, 42.04, 0.0, true, {{"bottom-cut-over-line", "4.2"}}},
                {"right edge", {{MatRefusal::right_edge_exceeded, -1}}, 0.0, -3.24, true, {{"right-edge-over-line", "3.2"}}},
                {"all three, the check held back", {{MatRefusal::tilt_exceeded, 0}, {MatRefusal::bottom_cut_exceeded, -1}, {MatRefusal::right_edge_exceeded, -1}}, 51.0, 4.06, false,
                    {{"tilt-over-line", "exceeded"}, {"bottom-cut-over-line", "5.1"}, {"right-edge-over-line", "4.1"}}},
            };
            for (const auto& c : overs) {
                GridCalls calls;
                rc::MatLinePolicy asked = rc::MatLinePolicy::stop;
                calls.make_answer = [&](const rc::Inputs& in) {
                    asked = in.mat_line_policy;
                    auto p = make(in);
                    if (c.ready) { p.ready = true; p.verification.performed = true; p.verification.passed = true; p.verification.state = cr::RegistrationState::verified; }
                    else {
                        p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                        p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"residual-shape"}; p.verification.evidence = StoppedFirstNothingCounted();
                    }
                    p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, "");
                    p.mat->over_line = c.over;
                    p.mat->bottom_cut_looked = true; p.mat->bottom_cut_mm = c.bottom_cut_mm;
                    p.mat->right_edge_looked = true; p.mat->right_edge.measured = true; p.mat->right_edge.value_mm = c.right_edge_mm;
                    for (const auto& over : c.over)
                        if (over.refusal == MatRefusal::right_edge_exceeded) p.mat->right_edge.findings = {over};
                    return p;
                };
                const auto r = MatRequest(settings, pair, mat, "staging-mat-over-line-" + std::to_string(serial++), GridComputation(Fake::ready, calls));
                const auto o = RunRecalibrationJob(r);
                CHECK(asked == rc::MatLinePolicy::offer);   // the product's policy asks the computation to offer a calibration past the lines
                std::vector<std::pair<std::string, std::string>> said;
                for (const auto& f : o.findings)
                    if (f.code == "tilt-over-line" || f.code == "bottom-cut-over-line" || f.code == "right-edge-over-line") {
                        said.emplace_back(f.code, f.reason);
                        CHECK(f.klass == FindingClass::unverified);
                    }
                if (said != c.said) std::cerr << "over-line case: " << c.name << std::endl;
                CHECK(said == c.said);
                CHECK(o.candidate.has_value() && !HasCode(o, "right-edge-not-confirmed") && !HasCode(o, "mat-refused"));
                if (!c.said.empty()) CHECK(o.verdict == RecalibrationVerdict::usable_unverified);   // offered, and never as confirmed
                const bool line = std::any_of(o.log_lines.begin(), o.log_lines.end(), [](const std::string& text) { return text.rfind("recalibration_mat_over_line ", 0) == 0 && text.find(" candidate=1") != std::string::npos; });
                CHECK(line == !c.over.empty());
                // Each finding has its own sentence on the screen: none falls to the default of the mat stage, and none calls the line one that stops.
                for (const auto& text : o.screen_lines)
                    CHECK(text.find("マットの方眼からの校正が成り立ちませんでした") == std::string::npos && text.find("止める線") == std::string::npos);
                CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && Snapshot(settings) == before);
            }
            // A tilt past its line and no candidate for another reason: the tilt is still said (it used to be the reason itself), after that reason,
            // and without sending to a sample.
            for (const auto& state : {std::pair<MatRefusal, const char*>{MatRefusal::tilt_exceeded, "exceeded-stopped"}, std::pair<MatRefusal, const char*>{MatRefusal::tilt_boundary, "boundary-stopped"}}) {
                GridCalls calls;
                calls.make_answer = [&](const rc::Inputs& in) {
                    auto p = make(in);
                    p.candidate.reset(); p.ready = false; p.refusals = {rc::Refusal::reestimate_not_verified};
                    p.verification.performed = true; p.verification.state = cr::RegistrationState::undetermined; p.verification.passed = false;
                    p.verification.reasons = {"too-few-points"}; p.verification.evidence = StoppedFirstNothingCounted();
                    p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, "");
                    p.mat->over_line = {{state.first, 0}};
                    return p;
                };
                const auto r = MatRequest(settings, pair, mat, "staging-mat-over-line-" + std::to_string(serial++), GridComputation(Fake::ready, calls));
                const auto o = RunRecalibrationJob(r);
                std::vector<std::pair<std::string, std::string>> said;
                std::size_t at = 0, tilt_at = 0;
                for (const auto& f : o.findings) {
                    ++at;
                    if (f.code == "tilt-over-line") { said.emplace_back(f.code, f.reason); tilt_at = at; }
                }
                CHECK(!o.candidate.has_value() && o.verdict == RecalibrationVerdict::unusable);
                CHECK(said == (std::vector<std::pair<std::string, std::string>>{{"tilt-over-line", state.second}}) && tilt_at > 1);
                const bool line = std::any_of(o.log_lines.begin(), o.log_lines.end(), [](const std::string& text) { return text.rfind("recalibration_mat_over_line ", 0) == 0 && text.find(" candidate=0") != std::string::npos; });
                const bool told = std::any_of(o.screen_lines.begin(), o.screen_lines.end(), [](const std::string& text) { return text.find("やり直す前に、カメラの向きも直してください") != std::string::npos; });
                CHECK(line && told);
                for (const auto& text : o.screen_lines) CHECK(text.find("見本の四隅") == std::string::npos && text.find("止める線") == std::string::npos);
                CHECK(AllPlain(o.log_lines) && AllPlain(o.screen_lines) && Snapshot(settings) == before);
            }
        }
        // The policy for a finding that says "checked and it looked wrong" (#470). `offer_with_warning` (the product's constant) offers the candidate that
        // the computation kept and says so in the log; `reject` leaves no candidate, as it was before. The lines of the mat path follow it: the
        // computation is asked to offer a calibration past them under the first, and to stop at them under the second.
        CHECK(kRecalibrationFoundWrongPolicy == FoundWrongPolicy::offer_with_warning);
        for (const auto policy : {FoundWrongPolicy::offer_with_warning, FoundWrongPolicy::reject}) {
            GridCalls calls;
            rc::MatLinePolicy asked = rc::MatLinePolicy::offer_tilt;
            calls.make_answer = [&](const rc::Inputs& in) {
                asked = in.mat_line_policy;
                auto p = make(in);
                p.refusals = {rc::Refusal::reestimate_not_verified}; p.verification.performed = true;
                p.verification.state = cr::RegistrationState::undetermined; p.verification.reasons = {"residual-shape"}; p.verification.evidence = StoppedFirstNothingCounted();
                p.mat->paper_shift = shift_of(rc::PaperShiftState::measured, "");
                return p;
            };
            auto r = MatRequest(settings, pair, mat, std::string("staging-mat-found-wrong-") + (policy == FoundWrongPolicy::reject ? "reject" : "offer"), GridComputation(Fake::ready, calls));
            r.found_wrong_policy = policy;
            const auto o = RunRecalibrationJob(r);
            CHECK(asked == (policy == FoundWrongPolicy::offer_with_warning ? rc::MatLinePolicy::offer : rc::MatLinePolicy::stop));
            const auto doubt = std::find_if(o.findings.begin(), o.findings.end(), [](const RecalibrationFinding& f) { return f.code == "reestimate-doubtful"; });
            CHECK(doubt != o.findings.end());
            if (doubt == o.findings.end()) continue;
            const bool said = std::any_of(o.log_lines.begin(), o.log_lines.end(), [](const std::string& line) { return line.rfind("recalibration_offered_with_warning codes=", 0) == 0 && line.find("reestimate-doubtful") != std::string::npos; });
            if (policy == FoundWrongPolicy::offer_with_warning)
                CHECK(o.candidate.has_value() && doubt->klass == FindingClass::unverified && o.verdict == RecalibrationVerdict::usable_unverified && said);
            else
                CHECK(!o.candidate.has_value() && doubt->klass == FindingClass::rejected && o.verdict == RecalibrationVerdict::unusable && !said && !o.ready);
            CHECK(Snapshot(settings) == before);
        }
    }
    {   // Mistakes of the caller are exceptions, as for the pair with the drawing.
        GridCalls calls;
        const auto base = MatRequest(settings, pair, mat, "staging-mat-mistake", GridComputation(Fake::ready, calls));
        auto no_path = base; no_path.mat_pair->original_a.clear();
        auto bad_time = base; bad_time.mat_pair->measured_at_utc = "yesterday";
        auto bad_id = base; bad_id.mat_pair->pair_id = "not a pair";
        for (const auto* request : {&no_path, &bad_time, &bad_id}) {
            bool threw = false;
            try { (void)RunRecalibrationJob(*request); } catch (const std::invalid_argument&) { threw = true; }
            CHECK(threw);
        }
        CHECK(!fs::exists(base.staging_folder) && calls.aliases.empty());
    }
    {   // Without the pair on the mat the job is the one of camera B alone: the measurement is not called, and the report has no `matGrid`.
        GridCalls calls;
        std::vector<std::string> ran;
        const auto r = Request(settings, pair, "staging-mat-absent", GridComputation(Fake::no_overlap, calls, {}, &ran));
        const auto o = RunRecalibrationJob(r);
        CHECK(ran.size() == 1 && calls.aliases.empty() && !o.mat_grid.has_value() && HasCode(o, "no-overlap"));
        CHECK(!Has(ReadAll(r.staging_folder / "recalibration-report.json"), "matGrid") && !HasLine(o.log_lines, "recalibration_mat_grid"));
    }
    CHECK(Snapshot(settings) == before);
}

// ---- The reasons that come with a refusal: on the screen, in the log, in the report and on the command line ----
double NumberOf(const json::JsonValue& v) { return std::stod(v.string); }
bool IsNull(const json::JsonValue& v) { return v.kind == json::JsonKind::null_value; }
// Whether the first occurrences of `names`, each searched from where the one before was found, come in this order.
bool InOrder(const std::string& text, std::initializer_list<const char*> names, std::size_t from = 0) {
    std::size_t at = from;
    for (const char* name : names) {
        const auto found = text.find(name, at);
        if (found == std::string::npos) { std::cerr << "not in order: " << name << std::endl; return false; }
        at = found + 1;
    }
    return true;
}
void SeparateReasons(const Pair& pair) {
    const auto settings = MakeSettings("settings-reasons");
    const auto before = Snapshot(settings);
    const auto wide = [](const fs::path& p) { return p.wstring(); };
    struct Row {Fake mode; const char* name; const char* code; const char* reason; const char* said; const char* not_said;};
    const Row rows[] = {
        {Fake::no_overlap, "staging-r-noov", "no-overlap", "insufficient-tiles", "2 台の写真に、重なっている所が見つかりません", "上下にずれて"},
        {Fake::band_uncovered, "staging-r-band", "band-uncovered", "bottom", "合成の範囲の下の端を B が写していません", "重なっている所が見つかりません"},
        {Fake::range_collapsed, "staging-r-coll", "range-collapsed", "no-width", "合成の範囲の幅が無くなります", "重なっている所が見つかりません"},
    };
    for (const auto& row : rows) {
        for (const auto policy : {UnverifiedPolicy::confirm_with_warning, UnverifiedPolicy::refuse_to_confirm}) {
            auto r = Request(settings, pair, std::string(row.name) + (policy == UnverifiedPolicy::confirm_with_warning ? "-c" : "-r"), FakeComputation(row.mode));
            r.unverified_policy = policy;
            const auto o = RunRecalibrationJob(r);
            CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && !o.candidate && o.findings.size() == 1 && OnlyClass(o, FindingClass::no_candidate));
            CHECK(o.findings.size() == 1 && o.findings[0].code == row.code && o.findings[0].reason == row.reason);
            // The screen says what happened in words (the code and the reason stay off it), and not what another refusal would say.
            CHECK(o.screen_lines.size() >= 2 && o.screen_lines.front() == "この校正は使えません" && Has(o.screen_lines[1], row.said));
            CHECK(!HasLine(o.screen_lines, row.not_said) && !HasLine(o.screen_lines, row.code) && !HasLine(o.screen_lines, row.reason));
            CHECK(HasLine(o.log_lines, std::string("recalibration_finding class=no-candidate code=") + row.code + " reason=" + row.reason));
            CHECK(AllPlain(o.screen_lines) && AllPlain(o.log_lines));
            // Whatever the policy and whatever the person acknowledges, none of the three is confirmed, and nothing is written.
            const auto confirmed = ConfirmRecalibration(o, settings, kHash, {true});
            CHECK(!confirmed.written && confirmed.reason == "not-usable");
            CHECK(!fs::exists(r.staging_folder / "review") && !fs::exists(r.staging_folder / "candidate-revision.json") && fs::exists(r.staging_folder / "recalibration-report.json"));
            const auto text = ReadAll(r.staging_folder / "recalibration-report.json");
            const auto report = Tree(text);
            CHECK(PlainRecord(text) && At(report, "verdict").string == "unusable" && !At(report, "unverified").boolean);
            const auto& findings = At(report, "findings").array;
            CHECK(findings.size() == 1 && At(findings[0], "class").string == "no-candidate" && At(findings[0], "code").string == row.code && At(findings[0], "reason").string == row.reason);
        }
    }
    CHECK(Snapshot(settings) == before);

    // The record of a wide search that found nothing: it ran, it says why, and every number it could not give is null. Nothing after it ran.
    {
        auto r = Request(settings, pair, "staging-r-noov-report", FakeComputation(Fake::no_overlap));
        (void)RunRecalibrationJob(r);
        const auto report = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
        const auto& search = At(report, "wideSearch");
        CHECK(search.kind == json::JsonKind::object && !At(search, "determined").boolean && At(search, "reason").string == "insufficient-tiles");
        CHECK(NumberOf(At(search, "tilesAgreed")) == 0 && NumberOf(At(search, "correspondences")) == 0);
        for (const char* key : {"txMm", "tyMm", "rzDeg", "residualRmsMm", "residualMaxMm"}) CHECK(IsNull(At(search, key)));
        CHECK(IsNull(At(report, "fineFitRaster")));
        const auto& display = At(report, "display");
        CHECK(!At(display, "hasStartMotion").boolean && IsNull(At(display, "startMotionRightMm")) && IsNull(At(display, "startMotionDownMm")) && IsNull(At(display, "startRotationClockwiseDeg")));
        CHECK(!At(display, "hasNew").boolean && IsNull(At(display, "heightNewPx")) && IsNull(At(display, "topNewMm")) && IsNull(At(display, "bottomNewMm")) && IsNull(At(display, "targetCoverShortfall")));
    }
    // A raster that B does not cover below: the wide search's pose is in the record and on the screen as a guide, the rows that are missing
    // are counted, and the fine stage did not run.
    {
        auto r = Request(settings, pair, "staging-r-band-report", FakeComputation(Fake::band_uncovered));
        const auto o = RunRecalibrationJob(r);
        const auto report = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
        const auto& search = At(report, "wideSearch");
        CHECK(At(search, "determined").boolean && At(search, "reason").string.empty() && NumberOf(At(search, "tilesAgreed")) == 21 && NumberOf(At(search, "correspondences")) == 14);
        CHECK(NumberOf(At(search, "txMm")) == -3.5 && NumberOf(At(search, "tyMm")) == 4.3 && NumberOf(At(search, "rzDeg")) == -0.8 &&
            NumberOf(At(search, "residualRmsMm")) == 1.25 && NumberOf(At(search, "residualMaxMm")) == 3.5);
        CHECK(IsNull(At(report, "fineFitRaster")));
        const auto& display = At(report, "display");
        CHECK(!At(display, "hasMotion").boolean && At(display, "hasStartMotion").boolean);
        CHECK(NumberOf(At(display, "startMotionRightMm")) == -3.5 && NumberOf(At(display, "startMotionDownMm")) == 4.3 && NumberOf(At(display, "startRotationClockwiseDeg")) == -0.8);
        const auto& shortfall = At(display, "targetCoverShortfall");
        CHECK(shortfall.kind == json::JsonKind::object && shortfall.object.size() == 5 && At(shortfall, "pose").string == "start" && NumberOf(At(shortfall, "rowsTop")) == 0 &&
            NumberOf(At(shortfall, "rowsBottom")) == 26 && NumberOf(At(shortfall, "topMm")) == 0 && std::abs(NumberOf(At(shortfall, "bottomMm")) - 2.6) < 1e-9);
        CHECK(!At(display, "hasNew").boolean && IsNull(At(display, "heightNewPx")) && IsNull(At(display, "topNewMm")) && IsNull(At(display, "bottomNewMm")) && IsNull(At(display, "widthNewPx")));
        CHECK(NumberOf(At(display, "heightPreviousPx")) == 1600 && NumberOf(At(display, "topPreviousMm")) == 100 && NumberOf(At(display, "bottomPreviousMm")) == 260);
        // The screen: the guide of the wide search stands in the place of the line that the fine stage's pose would have, and the rows are said.
        CHECK(HasLine(o.screen_lines, "大まかな探索で見た、A に対する B の位置の変化（目安。傾きと高さは測っていません）: 図面の左へ約 3.5 mm、上下は下へ約 4.3 mm、回り 約 0.8°（画面で見て反時計回り）"));
        CHECK(HasLine(o.screen_lines, "B が写っていない所: 合成の範囲の下の端から約 2.6 mm") && !HasLine(o.screen_lines, "求められませんでした") && !HasLine(o.screen_lines, "合成の画像の大きさ"));
        CHECK(HasLine(o.screen_lines, "「位置の変化」の行"));   // the sentence points at the line above, which is there
        // The same, with the cameras' own numbers, on the command line.
        const std::vector<std::wstring> args{L"--camera-a", wide(pair.frames.a), L"--camera-b", wide(pair.frames.b), L"--settings-folder", wide(settings), L"--staging", wide(root / "staging-r-band-cli")};
        std::ostringstream out;
        CHECK(RunRecalibrationCommand(args, out, kHash, kNow, FakeComputation(Fake::band_uncovered)) == 1);
        const auto text = out.str();
        CHECK(Has(text, "finding class=no-candidate code=band-uncovered reason=bottom"));
        CHECK(Has(text, "wide determined=1 reason=none tiles_agreed=21 correspondences=14 tx_mm=-3.5 ty_mm=4.3 rz_deg=-0.8 residual_rms_mm=1.25"));
        CHECK(Has(text, "start_motion right_mm=-3.5 down_mm=4.3 rotation_clockwise_deg=-0.8"));
        CHECK(Has(text, "target_cover_shortfall pose=start rows_top=0 rows_bottom=26 top_mm=0 bottom_mm=2.6"));
        CHECK(!Has(text, "fine_fit_raster") && !Has(text, "seam previous_mm=") && !Has(text, "motion right_mm=-3.5 down_mm=4.3 rotation_clockwise_deg=-0.8 tilt"));
        CHECK(Plain(text));
    }
    // A raster with no width: the same record without the rows.
    {
        auto r = Request(settings, pair, "staging-r-coll-report", FakeComputation(Fake::range_collapsed));
        const auto o = RunRecalibrationJob(r);
        const auto report = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
        CHECK(At(At(report, "wideSearch"), "determined").boolean && IsNull(At(report, "fineFitRaster")) && IsNull(At(At(report, "display"), "targetCoverShortfall")));
        CHECK(HasLine(o.screen_lines, "大まかな探索で見た、A に対する B の位置の変化") && !HasLine(o.screen_lines, "B が写っていない所"));
    }
    // The wide search that found nothing, on the command line.
    {
        const std::vector<std::wstring> args{L"--camera-a", wide(pair.frames.a), L"--camera-b", wide(pair.frames.b), L"--settings-folder", wide(settings), L"--staging", wide(root / "staging-r-noov-cli")};
        std::ostringstream out;
        CHECK(RunRecalibrationCommand(args, out, kHash, kNow, FakeComputation(Fake::no_overlap)) == 1);
        const auto text = out.str();
        CHECK(Has(text, "finding class=no-candidate code=no-overlap reason=insufficient-tiles"));
        CHECK(Has(text, "wide determined=0 reason=insufficient-tiles tiles_agreed=0 correspondences=0 tx_mm=none ty_mm=none rz_deg=none residual_rms_mm=none"));
        CHECK(!Has(text, "start_motion") && !Has(text, "target_cover_shortfall") && !Has(text, "fine_fit_raster") && Plain(text));
    }
    CHECK(Snapshot(settings) == before);
}

// A stop asked for after the computation is honoured at the next step: the outcome is "stopped", nothing is offered, and nothing that a
// confirmation would use is written (the settings folder is untouched, the staging folder holds no candidate and no sample).
void StopAfterTheComputation(const Pair& pair) {
    const auto settings = MakeSettings("settings-stop-late");
    const auto before = Snapshot(settings);
    {   // The stop comes when the computation returns: the proposal is dropped before the rebuild, the record and the sample.
        std::stop_source source;
        auto computation = FakeComputation(Fake::ready);
        const auto inner = computation.propose;
        computation.propose = [inner, &source](const rc::Inputs& in) { auto proposal = inner(in); source.request_stop(); return proposal; };
        auto r = Request(settings, pair, "staging-stop-late", computation);
        r.stop = source.get_token();
        std::vector<std::string> stages;
        r.on_stage = [&](RecalibrationStage s, double) { stages.emplace_back(RecalibrationStageCode(s)); };
        const auto o = RunRecalibrationJob(r);
        CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && !o.candidate && o.findings.size() == 1 && HasCode(o, "stopped"));
        // The numbers of the dropped proposal are not shown (the lines that remain are the "not found" lines of an empty result).
        CHECK(o.screen_lines.front() == "この校正は使えません" && HasLine(o.screen_lines, "中止しました") && !HasLine(o.screen_lines, "の位置の変化") && !HasLine(o.screen_lines, "画素"));
        CHECK(!o.facts.display.has_motion && !o.facts.display.has_new && !o.facts.gate.known && !o.facts.creation_checked);
        CHECK(std::find(stages.begin(), stages.end(), "sample") == stages.end() && std::find(stages.begin(), stages.end(), "crops") == stages.end());
        CHECK(Snapshot(settings) == before);
        const auto staged = Snapshot(r.staging_folder);
        CHECK(staged.size() == 1 && staged.count("recalibration-report.json") == 1);   // only the record of the run itself
        CHECK(!fs::exists(r.staging_folder / "review") && !fs::exists(r.staging_folder / "sample-originals"));
        const auto confirmed = ConfirmRecalibration(o, settings, kHash, {true});
        CHECK(!confirmed.written && confirmed.reason == "not-usable" && Snapshot(settings) == before);
    }
    {   // The stop comes while the sample is composed: the crops are not made and nothing is offered.
        std::stop_source source;
        auto r = Request(settings, pair, "staging-stop-sample", FakeComputation(Fake::ready));
        r.stop = source.get_token();
        std::vector<std::string> stages;
        r.on_stage = [&](RecalibrationStage s, double) { stages.emplace_back(RecalibrationStageCode(s)); if (s == RecalibrationStage::sample) source.request_stop(); };
        const auto o = RunRecalibrationJob(r);
        CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && !o.candidate && HasCode(o, "stopped") && o.findings.size() == 1);
        CHECK(std::find(stages.begin(), stages.end(), "crops") == stages.end() && !fs::exists(r.staging_folder / "seam-crops.png") && !o.seam_crops);
        CHECK(Snapshot(settings) == before);
        CHECK(!ConfirmRecalibration(o, settings, kHash, {true}).written);
    }
}

// A refusal that comes before the new plan is whole must not put the "after" side on the screen, in the report or on the command line: the
// width is known, the seam and the height are not. The pose puts B far beyond the sheet: the range is held inside the sheet and nothing is
// refused for the sheet (#468); what is left has no band of overlap, and that is the refusal.
void RefusedBeforeThePlan(const Pair& pair) {
    const auto settings = MakeSettings("settings-outside");
    const auto before = Snapshot(settings);
    auto r = Request(settings, pair, "staging-outside", FakeComputation(Fake::outside_sheet));
    const auto o = RunRecalibrationJob(r);
    {   // What the real pieces answer to this pose, for the log of the run.
        std::string codes;
        for (const auto& f : o.findings) codes += (codes.empty() ? "" : " ") + f.code;
        std::cerr << "refused before the plan: ready " << o.ready << ", candidate " << o.candidate.has_value() << ", verdict " << RecalibrationVerdictCode(o.verdict)
                  << ", findings " << codes << '\n';
    }
    CHECK(!o.ready && !o.candidate && HasCode(o, "band-uncovered") && !HasCode(o, "raster-outside-sheet") && o.verdict == RecalibrationVerdict::unusable);
    CHECK(!o.facts.display.has_new && o.facts.display.has_motion);
    CHECK(!HasLine(o.screen_lines, "継ぎ目の位置") && !HasLine(o.screen_lines, "合成の画像の大きさ") && !HasLine(o.screen_lines, "画素") && HasLine(o.screen_lines, "A に対する B の位置の変化"));
    const auto report = Tree(ReadAll(r.staging_folder / "recalibration-report.json"));
    const auto& display = At(report, "display");
    CHECK(!At(display, "hasNew").boolean && At(display, "seamXNewMm").kind == json::JsonKind::null_value && At(display, "widthNewPx").kind == json::JsonKind::null_value &&
        At(display, "rightNewMm").kind == json::JsonKind::null_value && At(display, "seamXPreviousMm").kind == json::JsonKind::number);
    CHECK(Snapshot(settings) == before);
    // The command line prints the same facts: no line for the new seam and the new raster.
    const auto wide = [](const fs::path& p) { return p.wstring(); };
    const std::vector<std::wstring> args{L"--camera-a", wide(pair.frames.a), L"--camera-b", wide(pair.frames.b), L"--settings-folder", wide(settings), L"--staging", wide(root / "staging-outside-cli")};
    std::ostringstream out;
    CHECK(RunRecalibrationCommand(args, out, kHash, kNow, FakeComputation(Fake::outside_sheet)) == 1);
    const auto text = out.str();
    CHECK(Has(text, "code=band-uncovered") && !Has(text, "code=raster-outside-sheet") && Has(text, "motion right_mm=") && !Has(text, "seam previous_mm=") && !Has(text, "raster_width_px") && !Has(text, "screen 合成の画像の大きさ"));
    CHECK(Snapshot(settings) == before);
}

// A hand adjustment beyond the range (pose_outside_envelope): the reader refuses it ("calibrate again"); the calibration may start from it
// (#434). The recalibrated revision has base pose 0 and ends the state. A chain that cannot be read at all is refused as before.
void OutsideEnvelope(const Pair& pair) {
    const auto settings = MakeSettings("settings-outside-range");
    const m2e::LayerTwoStrainDesignV3 layer{64.0, 0.5};
    FixedConditionV3Request beyond;
    beyond.settings_folder = settings; beyond.kind = m2e::FixedCompositeRevisionKind::manual_adjustment; beyond.layer_two = layer;
    beyond.entered = m2e::FixedCompositeRevisionChangeV3::Entered{120.0, 0.0, 0.0};   // 12 mm at 254 DPI: beyond the 5 mm of this test's range
    const auto written = MakeFixedCompositeConditionV3File(beyond, kHash, kNow);
    CHECK(written.made && written.outside_envelope);
    const auto selection = m2e::SelectFixedComposite(settings / m2e::kFixedCompositeConditionName, kHash);
    CHECK(!selection.loaded && selection.reason == m2e::FixedCompositeSkip::pose_outside_envelope);
    const auto active = Active(settings);
    CHECK(active && active->condition.revision.sequence == 2 && active->condition.revision.change.kind == m2e::FixedCompositeRevisionKind::manual_adjustment);
    if (!active) return;
    const auto before = Snapshot(settings);

    auto request = Request(settings, pair, "staging-outside-range", FakeComputation(Fake::ready));
    const auto o = RunRecalibrationJob(request);
    // It went on: the parent is the revision beyond the range, the new revision is number 3, nothing was written into the settings.
    CHECK(!HasCode(o, "no-v3-condition") && o.candidate.has_value() && o.sequence == 3 && o.parent_sha256 == active->file_sha256);
    CHECK(o.candidate && o.candidate->condition.revision.parent_sha256 == std::optional<std::string>(active->file_sha256) && o.candidate->condition.base_pose.IsZero() &&
        o.candidate->condition.revision.change.kind == m2e::FixedCompositeRevisionKind::recalibrated);
    CHECK(Snapshot(settings) == before && HasLine(o.log_lines, "recalibration_condition_outside_envelope=1"));
    // The changes are counted from the profile's own placement: the same 30 mm as for a calibration that was never adjusted, and the screen says so.
    CHECK(o.facts.display.previous_outside_envelope && o.facts.display.has_motion && std::abs(o.facts.display.motion.camera_motion_mm.x - 30.0) < 0.5);
    CHECK(HasLine(o.screen_lines, "前の手直しは範囲の外だったため、校正の位置からの変化を出します") && HasLine(o.screen_lines, "A に対する B の位置の変化: 図面の右へ約 "));
    CHECK(AllPlain(o.screen_lines) && AllPlain(o.log_lines));
    // The usual run does not say it.
    const auto plain_settings = MakeSettings("settings-in-range");
    const auto usual = RunRecalibrationJob(Request(plain_settings, pair, "staging-in-range", FakeComputation(Fake::ready)));
    CHECK(usual.candidate && !usual.facts.display.previous_outside_envelope && !HasLine(usual.screen_lines, "前の手直しは範囲の外だった") && !HasLine(usual.log_lines, "outside_envelope"));
    // Confirmed (an unchecked calibration, with the acknowledgement): revision 3 is written, and the reader that refused revision 2 reads it, inside the range.
    CHECK(ConfirmRecalibration(o, settings, kHash, {}).reason == "not-acknowledged");
    const auto confirmed = ConfirmRecalibration(o, settings, kHash, {true});
    CHECK(confirmed.written && confirmed.sequence == 3);
    const auto after = m2e::SelectFixedComposite(settings / m2e::kFixedCompositeConditionName, kHash);
    const auto* v3 = after.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*after.loaded) : nullptr;
    CHECK(after.IsV3() && v3 && v3->condition.revision.sequence == 3 && v3->file_sha256 == confirmed.revision_sha256 && v3->condition.base_pose.IsZero());

    // What cannot be read at all is refused as before: a file in the revisions folder that is not a revision, a profile that is gone, a v1/v2 file beside.
    const auto revisions = std::string(m2e::kFixedCompositeRevisionFolderName);
    const auto broken = [&](const char* name, const std::function<void(const fs::path&)>& spoil) {
        const auto copy = root / name;
        CopyFolder(settings, copy);
        fs::remove(copy / revisions / "r000003.json");   // back to the revision beyond the range, in force again
        CHECK(m2e::SelectFixedComposite(copy / m2e::kFixedCompositeConditionName, kHash).reason == m2e::FixedCompositeSkip::pose_outside_envelope);
        spoil(copy);
        const auto snapshot = Snapshot(copy);
        auto r = Request(copy, pair, std::string("staging-") + name, FakeComputation(Fake::ready));
        const auto refused = RunRecalibrationJob(r);
        CHECK(!refused.ready && !refused.candidate && HasCode(refused, "no-v3-condition") && !fs::exists(r.staging_folder) && Snapshot(copy) == snapshot);
    };
    broken("settings-outside-foreign", [&](const fs::path& copy) { std::ofstream(copy / revisions / "notes.txt") << "x"; });
    broken("settings-outside-noprofile", [&](const fs::path& copy) {
        const auto name = Active(copy)->condition.source.profile_file;
        fs::remove(copy / name);
    });
    broken("settings-outside-v2", [&](const fs::path& copy) { std::ofstream(copy / "wpd-fixed-composite-condition.json") << "{}"; });
}

// ---- 3. A whole job with a sample, and the confirmation ----
void Reports(const RecalibrationJobOutcome& o, const fs::path& staging, const std::string& verdict, const std::string& policy, const Pair& pair) {
    const auto report = Tree(ReadAll(staging / "recalibration-report.json"));
    CHECK(At(report, "schema").string == "a0.pair-recalibration-report.v1" && At(report, "pairId").string == "pair-0042");
    {
        const auto text = ReadAll(staging / "recalibration-report.json");
        CameraFields(text, report);
        // The hashes of the two originals, keyed by alias, in the alias order.
        const auto& originals = At(report, "originalSha256");
        CHECK(originals.kind == json::JsonKind::object && originals.object.size() == 2);
        CHECK(At(originals, "CAM-A").string == HashOf(ReadAll(pair.frames.a)) && At(originals, "CAM-B").string == HashOf(ReadAll(pair.frames.b)));
        CHECK(Has(text, "\"originalSha256\":{\"CAM-A\":\"" + HashOf(ReadAll(pair.frames.a)) + "\",\"CAM-B\":\"" + HashOf(ReadAll(pair.frames.b)) + "\"}"));
        // The distances of the seam to the photographs' edges, keyed by alias; no field names a camera by a letter.
        const auto& share = At(At(report, "display"), "edgeShare");
        CHECK(share.kind == json::JsonKind::object && share.object.size() == 2);
        // A value that is null (the seam's distance was not measured) is not read as a number.
        const bool share_numbers = At(share, "CAM-A").kind == json::JsonKind::number && At(share, "CAM-B").kind == json::JsonKind::number;
        CHECK(share_numbers);
        CHECK(share_numbers && std::abs(std::stod(At(share, "CAM-A").string) - o.facts.display.edge_share_a) < 1e-6 && std::abs(std::stod(At(share, "CAM-B").string) - o.facts.display.edge_share_b) < 1e-6);
        CHECK(Has(text, "\"edgeShare\":{\"CAM-A\":") && Has(text, ",\"CAM-B\":"));
        for (const char* old : {"\"originals\"", "cameraASha256", "cameraBSha256", "edgeShareA", "edgeShareB"}) CHECK(!Has(text, old));
    }
    CHECK(At(report, "verdict").string == verdict && At(report, "unverifiedPolicy").string == policy);
    CHECK(At(report, "unverified").boolean == (verdict == "usable-unverified"));
    CHECK(At(report, "findings").array.size() == o.findings.size());
    CHECK(At(report, "parent").object.at("revisionSha256").string == o.parent_sha256);
    CHECK(At(At(report, "sample"), "gateKnown").boolean == o.facts.gate.known);
    if (o.facts.gate.known) CHECK(At(At(report, "sample"), "gateState").string == std::string(gate::GateStateCode(o.facts.gate.state)));
    if (o.candidate) CHECK(At(At(report, "candidate"), "revisionSha256").string == o.candidate->sha256);
    // The report holds codes and numbers: no path, no machine identifier, no sentence.
    const auto text = ReadAll(staging / "recalibration-report.json");
    CHECK(PlainRecord(text) && !Has(text, "使えません") && !Has(text, "未確認"));
    // The members that were there are where they were, in their order, and the new ones stand beside the ones they belong to.
    CHECK(InOrder(text, {"\"schema\":", "\"pairId\":", "\"referenceCamera\":", "\"targetCamera\":", "\"verdict\":", "\"unverified\":", "\"unverifiedPolicy\":", "\"findings\":",
        "\"originalSha256\":", "\"parent\":", "\"candidate\":", "\"wideSearch\":", "\"fineFitRaster\":", "\"estimate\":{", "\"sample\":", "\"display\":"}));
    const auto display_at = text.find("\"display\":");
    CHECK(display_at != std::string::npos && InOrder(text, {"\"hasMotion\":", "\"motionRightMm\":", "\"motionDownMm\":", "\"rotationClockwiseDeg\":", "\"tiltDeg\":", "\"heightPercent\":",
        "\"hasStartMotion\":", "\"startMotionRightMm\":", "\"startMotionDownMm\":", "\"startRotationClockwiseDeg\":", "\"hasOverlap\":", "\"narrowestOverlapMm\":", "\"hasNew\":",
        "\"seamXPreviousMm\":", "\"seamXNewMm\":", "\"widthPreviousPx\":", "\"widthNewPx\":", "\"heightPreviousPx\":", "\"heightNewPx\":", "\"rightPreviousMm\":", "\"rightNewMm\":",
        "\"topPreviousMm\":", "\"bottomPreviousMm\":", "\"topNewMm\":", "\"bottomNewMm\":", "\"hasEdgeDistance\":", "\"edgeShare\":", "\"targetCoverShortfall\":"}, display_at));
    // What the stand-in's computation left: the wide search, the raster of the fine stage, and the sizes and edges of the raster before and after.
    const auto& wide = At(report, "wideSearch");
    CHECK(wide.kind == json::JsonKind::object && At(wide, "determined").boolean && At(wide, "reason").string.empty() && NumberOf(At(wide, "tilesAgreed")) == 21 && NumberOf(At(wide, "correspondences")) == 14);
    CHECK(NumberOf(At(wide, "txMm")) == 30 && NumberOf(At(wide, "tyMm")) == -1.7 && NumberOf(At(wide, "rzDeg")) == 0.8 && NumberOf(At(wide, "residualRmsMm")) == 1.25 && NumberOf(At(wide, "residualMaxMm")) == 3.5);
    const auto& fine = At(report, "fineFitRaster");
    CHECK(fine.kind == json::JsonKind::object && fine.object.size() == 5 && NumberOf(At(fine, "widthPx")) == 1800 && NumberOf(At(fine, "heightPx")) == 1600 &&
        NumberOf(At(fine, "topMm")) == 100 && NumberOf(At(fine, "bottomMm")) == 260 && NumberOf(At(fine, "rightMm")) == 740);
    const auto& display = At(report, "display");
    CHECK(!At(display, "hasStartMotion").boolean && IsNull(At(display, "startMotionRightMm")) && IsNull(At(display, "startMotionDownMm")) && IsNull(At(display, "startRotationClockwiseDeg")));
    CHECK(IsNull(At(display, "targetCoverShortfall")));
    CHECK(At(display, "hasNew").boolean && NumberOf(At(display, "heightPreviousPx")) == 1600 && NumberOf(At(display, "heightNewPx")) == o.facts.display.height_new_px);
    CHECK(NumberOf(At(display, "topPreviousMm")) == 100 && NumberOf(At(display, "bottomPreviousMm")) == 260 && NumberOf(At(display, "topNewMm")) == 100 && NumberOf(At(display, "bottomNewMm")) == 260);
}

void WholeJob(const Pair& pair) {
    const auto settings = MakeSettings("settings-whole");
    const auto before = Snapshot(settings);
    std::vector<std::string> stages;
    std::vector<double> stage_seconds;
    auto request = Request(settings, pair, "staging-whole", FakeComputation(Fake::ready));
    request.on_stage = [&](RecalibrationStage s, double seconds) { stages.emplace_back(RecalibrationStageCode(s)); stage_seconds.push_back(seconds); };
    const auto began = std::chrono::steady_clock::now();
    const auto o = RunRecalibrationJob(request);
    std::cerr << "whole job: " << Since(began) << " s, verdict " << RecalibrationVerdictCode(o.verdict) << ", gate " << (o.facts.gate.known ? gate::GateStateCode(o.facts.gate.state) : "unknown")
              << ", findings";
    for (const auto& f : o.findings) std::cerr << ' ' << f.code << '(' << FindingClassCode(f.klass) << ')';
    std::cerr << '\n';

    // The stages arrive in order, with seconds that do not go back.
    const std::vector<std::string> expected{"read-condition", "decode", "wide-search", "fine-fit", "bake", "check", "verify", "sample", "crops"};
    if (stages != expected) { std::cerr << "stages:"; for (const auto& n : stages) std::cerr << ' ' << n; std::cerr << std::endl; }
    CHECK(stages == expected);
    CHECK(std::is_sorted(stage_seconds.begin(), stage_seconds.end()));
    // The sample came back with something to show, and the flat sheet could not be measured: an unchecked calibration, with nothing found wrong.
    CHECK(o.candidate.has_value() && o.facts.gate.known && o.facts.creation_checked);
    CHECK(o.verdict == RecalibrationVerdict::usable_unverified && o.ready && o.unverified());
    CHECK(OnlyClass(o, FindingClass::unverified));
    // A flat sheet: the estimate lacks marks and the gate measured nothing. Told by the codes of the reasons and of the gate's findings, not by the state.
    CHECK(HasCode(o, "sample-estimate-undetermined") && HasCode(o, "gate-nothing-measured") && !HasCode(o, "sample-estimate-doubtful") && !HasCode(o, "gate-unknown"));
    CHECK(Has(o.screen_lines.front(), "未確認の校正"));
    CHECK(HasLine(o.screen_lines, "継ぎ目のずれ: 測れ"));   // the gate's result is on the screen, as a fact (what was measured)
    CHECK(HasLine(o.screen_lines, "継ぎ目のずれを確かめられませんでした"));   // and the finding says that it was not checked
    CHECK(HasLine(o.screen_lines, "A に対する B の位置の変化: 図面の右へ約 ") && HasLine(o.screen_lines, "範囲の検査: 通りました"));
    CHECK(o.facts.display.has_motion && std::abs(o.facts.display.motion.camera_motion_mm.x - 30.0) < 0.5);
    CHECK(o.thumbnail.width > 0 && o.thumbnail.height > 0);
    CHECK(AllPlain(o.screen_lines) && AllPlain(o.log_lines));
    CHECK(HasLine(o.log_lines, "recalibration_verdict verdict=usable-unverified unverified=1") && HasLine(o.log_lines, "settings_written=0") && HasLine(o.log_lines, "camera_operations=0"));
    CHECK(HasLine(o.log_lines, "recalibration_finding class=unverified"));
    // The two policies of the classification are on the verdict line, after the fields that were there.
    CHECK(HasLine(o.log_lines, "settings_written=0 suspect_content_policy=reject line_not_met_policy=allow-with-warning"));
    // The raster that the candidate has, against the one in force: one line with the four numbers (the width follows B here, the height stays).
    {
        const auto& d = o.facts.display;
        CHECK(d.has_new && d.width_new_px != d.width_previous_px && d.height_new_px == d.height_previous_px);
        CHECK(HasLine(o.log_lines, "recalibration_raster width_px=" + std::to_string(d.width_previous_px) + "->" + std::to_string(d.width_new_px) +
            " height_px=" + std::to_string(d.height_previous_px) + "->" + std::to_string(d.height_new_px) + " top_mm="));
    }
    // The job read the settings and wrote nothing there.
    CHECK(Snapshot(settings) == before);
    // The record in the staging folder: what a confirmation would write, by its hashes; the sample; the report.
    const auto& s = request.staging_folder;
    CHECK(fs::exists(s / "review" / "uncalibrated-review.json") && fs::exists(s / "review" / "uncalibrated-review.jpg") && fs::exists(s / "recalibration-report.json"));
    CHECK(!fs::exists(s / "sample-originals") && !fs::exists(s / "confirmation.json"));   // canonical originals are used where they are
    if (o.candidate) {
        const auto& c = *o.candidate;
        CHECK(HashOf(ReadAll(s / "estimate-record.json")) == c.condition.revision.change.report_sha256.value_or(""));
        CHECK(HashOf(ReadAll(s / "candidate-profile.json")) == c.condition.source.profile_file_sha256 && ReadAll(s / "candidate-profile.json") == c.profile_bytes);
        CHECK(HashOf(ReadAll(s / "candidate-revision.json")) == c.sha256 && ReadAll(s / "candidate-revision.json") == c.text);
        CHECK(c.condition.revision.sequence == 2 && o.sequence == 2 && c.condition.revision.change.kind == m2e::FixedCompositeRevisionKind::recalibrated);
        CHECK(c.condition.revision.change.pair_id == std::optional<std::string>("pair-0042") && o.parent_sha256 == Active(settings)->file_sha256);
        CHECK(c.condition.seam.origin == m2e::FixedSeamOrigin::band_center_provisional && c.condition.raster.width_pixels > Active(settings)->condition.raster.width_pixels);   // the owner's Q1 and Q2
    }
    // The sample is the composite of the candidate: a v8 report that names the candidate's revision.
    {
        const auto saved = m2e::LoadSavedStillReview(s / "review" / "uncalibrated-review.json");
        CHECK(saved.fixed_composite_registration.has_value());
        if (saved.fixed_composite_registration && o.candidate) {
            CHECK(saved.fixed_composite_registration->condition_sha256 == o.candidate->sha256 && saved.fixed_composite_registration->condition_sequence == 2);
            CHECK(saved.fixed_composite_registration->profile_file_sha256 == o.candidate->condition.source.profile_file_sha256);
        }
    }
    Reports(o, s, "usable-unverified", "confirm-with-warning", pair);

    // ---- The confirmation ----
    const auto fresh = [&](const std::string& name) { const auto copy = root / name; CopyFolder(settings, copy); return copy; };
    {   // An unchecked calibration needs the person's acknowledgement.
        const auto copy = fresh("confirm-noack");
        const auto b = Snapshot(copy);
        for (const auto& options : {RecalibrationConfirmOptions{}, RecalibrationConfirmOptions{false}}) {
            const auto r = ConfirmRecalibration(o, copy, kHash, options);
            CHECK(!r.written && r.reason == "not-acknowledged" && Has(r.message, "警告を見たうえで") && Snapshot(copy) == b);
        }
    }
    const auto confirmed = fresh("confirm-ack");
    {
        const auto b = Snapshot(confirmed);
        const auto r = ConfirmRecalibration(o, confirmed, kHash, {true});
        CHECK(r.written && r.reason.empty() && r.unverified && r.sequence == 2 && r.revision_sha256 == o.candidate->sha256);
        CHECK(Has(r.message, "未確認の校正として更新しました（改訂 2）") && HasLine(r.log_lines, "recalibration_confirmed=1 sequence=2 unverified=1 acknowledged=1"));
        // Exactly a profile copy and a revision were added; nothing that was there changed.
        const auto after = Snapshot(confirmed);
        std::vector<std::string> added;
        for (const auto& [name, bytes] : after) {
            const auto it = b.find(name);
            if (it == b.end()) added.push_back(name);
            else CHECK(it->second == bytes);
        }
        // The window keeps the mark of the calibration as well (RecalibrationMarkWrite::keep): a profile copy, a revision and the mark.
        const std::string window_mark = std::string(kRecalibrationMarkFolderName) + "/" + *RecalibrationMarkFileName(o.candidate->condition.source.profile_file_sha256);
        CHECK(after.size() == b.size() + 3 && added.size() == 3);
        CHECK(std::find(added.begin(), added.end(), "wpd-fixed-composite-revisions/r000002.json") != added.end());
        CHECK(std::find(added.begin(), added.end(), o.candidate->profile_name) != added.end());
        CHECK(std::find(added.begin(), added.end(), window_mark) != added.end());
        CHECK(after.at(window_mark) == FormatRecalibrationMark(o.candidate->condition.source.profile_file_sha256, RecalibrationUnverifiedKindOf(o.verdict, o.findings)));
        // The revision in force is the candidate, read the way a capture reads it (by the setup's condition name), with the new profile.
        const auto selection = m2e::SelectFixedComposite(confirmed / m2e::kFixedCompositeConditionName, kHash);
        const auto* v3 = selection.loaded ? std::get_if<m2e::LoadedFixedCompositeConditionV3>(&*selection.loaded) : nullptr;
        CHECK(selection.IsV3() && v3 && v3->file_sha256 == r.revision_sha256 && v3->condition.revision.sequence == 2 && v3->profile.profile_file_sha256 == o.candidate->condition.source.profile_file_sha256);
        // The mark of an unchecked calibration is beside the report.
        const auto mark = Tree(ReadAll(request.staging_folder / "confirmation.json"));
        CHECK(At(mark, "schema").string == "a0.pair-recalibration-confirmation.v1" && At(mark, "unverified").boolean && At(mark, "acknowledged").boolean &&
            At(mark, "verdict").string == "usable-unverified" && At(mark, "revisionSha256").string == r.revision_sha256 && PlainRecord(ReadAll(request.staging_folder / "confirmation.json")));
        {
            const auto record = ParseRecalibrationConfirmation(ReadAll(request.staging_folder / "confirmation.json"));
            CHECK(At(mark, "unverifiedKind").string == "unchecked" && record && record->unverified && record->kind == RecalibrationUnverifiedKind::unchecked && !record->seam_maximum_px);
        }
        // It names the two cameras, and it stays far below what the reader of the mark takes (4 KiB).
        CameraFields(ReadAll(request.staging_folder / "confirmation.json"), mark);
        CHECK(ReadAll(request.staging_folder / "confirmation.json").size() < 1024);
        // The same outcome a second time: the revision in force is no longer its parent. Refused, nothing written.
        const auto again_before = Snapshot(confirmed);
        const auto again = ConfirmRecalibration(o, confirmed, kHash, {true});
        CHECK(!again.written && again.reason == "condition-changed" && Has(again.message, "撮り直してください") && Snapshot(confirmed) == again_before);
    }
    {   // The condition changed after the job (another revision came in): refused, and nothing is written.
        const auto copy = fresh("confirm-moved");
        m2e::LayerTwoStrainDesignV3 layer{64.0, 0.5};
        FixedConditionV3Request tool;
        tool.settings_folder = copy; tool.kind = m2e::FixedCompositeRevisionKind::manual_adjustment; tool.layer_two = layer;
        tool.entered = m2e::FixedCompositeRevisionChangeV3::Entered{0.5, 0.0, 0.0};
        CHECK(MakeFixedCompositeConditionV3File(tool, kHash, kNow).made);
        const auto b = Snapshot(copy);
        const auto r = ConfirmRecalibration(o, copy, kHash, {true});
        CHECK(!r.written && r.reason == "condition-changed" && Snapshot(copy) == b && Active(copy)->condition.revision.sequence == 2);
    }
    {   // A partial file of the next revision (a writer that died): the write is refused and the earlier revision stays in force.
        const auto copy = fresh("confirm-partial");
        { std::ofstream(copy / std::string(m2e::kFixedCompositeRevisionFolderName) / "r000002.json.partial") << "x"; }
        const auto r = ConfirmRecalibration(o, copy, kHash, {true});
        CHECK(!r.written && r.reason == "write-failed" && Has(r.message, "前の校正のまま"));
        const auto active = Active(copy);
        CHECK(active && active->condition.revision.sequence == 1 && active->file_sha256 == o.parent_sha256 && !fs::exists(copy / std::string(m2e::kFixedCompositeRevisionFolderName) / "r000002.json"));
        // The profile copy may be there (named by its content, harmless); it is the candidate's own bytes.
        if (fs::exists(copy / o.candidate->profile_name)) CHECK(ReadAll(copy / o.candidate->profile_name) == o.candidate->profile_bytes);
    }
    {   // A file of the profile's name with other bytes is never replaced; no revision is written.
        const auto copy = fresh("confirm-collision");
        { std::ofstream(copy / o.candidate->profile_name, std::ios::binary) << "other bytes"; }
        auto b = Snapshot(copy);
        const auto r = ConfirmRecalibration(o, copy, kHash, {true});
        // The mark is placed before the profile copy, so it stays when the copy is refused (named by the profile, it does no harm); nothing else changes.
        b[std::string(kRecalibrationMarkFolderName) + "/" + *RecalibrationMarkFileName(o.candidate->condition.source.profile_file_sha256)] =
            FormatRecalibrationMark(o.candidate->condition.source.profile_file_sha256, RecalibrationUnverifiedKindOf(o.verdict, o.findings));
        CHECK(!r.written && r.reason == "write-failed" && Snapshot(copy) == b && Active(copy)->condition.revision.sequence == 1);
    }
    {   // What is written is what was checked: an outcome whose bytes were altered is not written.
        const auto copy = fresh("confirm-altered");
        const auto b = Snapshot(copy);
        auto altered = o;
        altered.candidate->profile_bytes += " ";
        CHECK(ConfirmRecalibration(altered, copy, kHash, {true}).reason == "write-failed");
        auto text = o;
        text.candidate->text += " ";
        CHECK(ConfirmRecalibration(text, copy, kHash, {true}).reason == "write-failed");
        auto other_parent = o;
        other_parent.parent_sha256 = std::string(64, 'f');
        CHECK(ConfirmRecalibration(other_parent, copy, kHash, {true}).reason == "not-usable");
        CHECK(Snapshot(copy) == b);
    }
    {   // An outcome that is not usable, or empty, writes nothing.
        const auto copy = fresh("confirm-empty");
        const auto b = Snapshot(copy);
        CHECK(ConfirmRecalibration(RecalibrationJobOutcome{}, copy, kHash, {true}).reason == "not-usable");
        auto unusable = o;
        unusable.verdict = RecalibrationVerdict::unusable; unusable.ready = false;
        CHECK(ConfirmRecalibration(unusable, copy, kHash, {true}).reason == "not-usable");
        bool threw = false;
        try { (void)ConfirmRecalibration(o, copy, nullptr, {true}); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw && Snapshot(copy) == b);
    }

    // ---- The way back ----
    // The recalibrated revision is a revision like the others: a hand adjustment on top of it works, and a rollback within its profile works.
    // A rollback to the revision before it is refused by the tool (the profile differs): the way back from a recalibration is to recalibrate again.
    {
        m2e::LayerTwoStrainDesignV3 layer{64.0, 0.5};
        FixedConditionV3Request back;
        back.settings_folder = confirmed; back.kind = m2e::FixedCompositeRevisionKind::rollback; back.restore_sequence = 1; back.layer_two = layer;
        const auto b = Snapshot(confirmed);
        const auto refused = MakeFixedCompositeConditionV3File(back, kHash, kNow);
        CHECK(!refused.made && Has(refused.message, "別の rig") && Snapshot(confirmed) == b);
        FixedConditionV3Request adjust;
        adjust.settings_folder = confirmed; adjust.kind = m2e::FixedCompositeRevisionKind::manual_adjustment; adjust.layer_two = layer;
        adjust.entered = m2e::FixedCompositeRevisionChangeV3::Entered{0.5, 0.0, 0.0};
        CHECK(MakeFixedCompositeConditionV3File(adjust, kHash, kNow).made && Active(confirmed)->condition.revision.sequence == 3);
        FixedConditionV3Request within;
        within.settings_folder = confirmed; within.kind = m2e::FixedCompositeRevisionKind::rollback; within.restore_sequence = 2; within.layer_two = layer;
        const auto made = MakeFixedCompositeConditionV3File(within, kHash, kNow);
        const auto active = Active(confirmed);
        CHECK(made.made && active && active->condition.revision.sequence == 4 && active->condition.revision.change.kind == m2e::FixedCompositeRevisionKind::rollback &&
            active->condition.source.profile_file == o.candidate->condition.source.profile_file && active->condition.base_pose.IsZero());
    }
}

// The refuse policy end to end: the same unchecked calibration is not offered, and the screen still shows what was measured.
void RefusePolicy(const Pair& pair) {
    const auto settings = MakeSettings("settings-refuse");
    const auto before = Snapshot(settings);
    auto request = Request(settings, pair, "staging-refuse", FakeComputation(Fake::ready));
    request.unverified_policy = UnverifiedPolicy::refuse_to_confirm;
    const auto o = RunRecalibrationJob(request);
    CHECK(o.verdict == RecalibrationVerdict::unusable && !o.ready && o.candidate.has_value() && OnlyClass(o, FindingClass::unverified));
    CHECK(o.screen_lines.front() == "この校正は使えません" && HasLine(o.screen_lines, "確かめられませんでした") && HasLine(o.screen_lines, "継ぎ目のずれ:"));
    const auto r = ConfirmRecalibration(o, settings, kHash, {true});
    CHECK(!r.written && r.reason == "not-usable" && Snapshot(settings) == before);
    Reports(o, request.staging_folder, "unusable", "refuse-to-confirm", pair);
}

// A check on the new profile that could not be made: the computation lets the candidate go, the job makes it again from the pose; the
// originals have names the review writer does not take, so the job copies them beside the record.
void UncheckedProfile(const Pair& pair) {
    const auto settings = MakeSettings("settings-unchecked");
    const auto before = Snapshot(settings);
    auto request = Request(settings, pair, "staging-unchecked", FakeComputation(Fake::check_not_trusted), true);
    const auto o = RunRecalibrationJob(request);
    CHECK(o.candidate.has_value() && o.verdict == RecalibrationVerdict::usable_unverified && OnlyClass(o, FindingClass::unverified));
    CHECK(HasCode(o, "reestimate-not-verified") && HasLine(o.screen_lines, "新しい校正での確かめが、確かな値になりませんでした"));
    CHECK(fs::exists(request.staging_folder / "sample-originals" / "CAM-A" / "original.jpg") && fs::exists(request.staging_folder / "sample-originals" / "CAM-B" / "original.jpg"));
    CHECK(Snapshot(settings) == before && AllPlain(o.screen_lines) && AllPlain(o.log_lines));
    CHECK(o.candidate && o.candidate->condition.revision.sequence == 2 && o.facts.display.has_motion);
    Reports(o, request.staging_folder, "usable-unverified", "confirm-with-warning", pair);
    // It confirms like any other unchecked calibration, with the acknowledgement.
    const auto copy = root / "settings-unchecked-copy";
    CopyFolder(settings, copy);
    CHECK(ConfirmRecalibration(o, copy, kHash, {}).reason == "not-acknowledged");
    const auto done = ConfirmRecalibration(o, copy, kHash, {true});
    CHECK(done.written && done.unverified && Active(copy)->file_sha256 == done.revision_sha256);
}

// A seam that does not reach the gate's line while both estimates were verified: the sample of a flat pair cannot make the gate fail, so the
// outcome of an unchecked calibration is given the finding that the classification gives (the same steps as the end of the job), and the
// confirmation and the words that follow are the ones that run.
void LineNotMetConfirmation(const Pair& pair) {
    const auto settings = MakeSettings("settings-line-not-met");
    auto request = Request(settings, pair, "staging-line-not-met", FakeComputation(Fake::ready));
    const auto base = RunRecalibrationJob(request);
    CHECK(base.candidate.has_value());
    if (!base.candidate) return;
    auto o = base;
    o.findings = {RecalibrationFinding{FindingClass::unverified, "gate-line-not-met", {}}};
    o.facts.gate.known = true; o.facts.gate.state = gate::GateState::fail; o.facts.gate.cause = gate::GateCause::lift;
    o.facts.gate.maximum_px = 2.5; o.facts.gate.limit_px = 1.1; o.facts.gate.pitch_mm = 0.1; o.facts.gate.measured_share = 0.9;
    o.verdict = DecideVerdict(o.findings, request.unverified_policy, o.candidate.has_value());
    o.ready = o.verdict != RecalibrationVerdict::unusable;
    o.screen_lines = RecalibrationScreenLines(o.verdict, o.findings, o.facts);
    CHECK(o.verdict == RecalibrationVerdict::usable_unverified && o.ready && o.unverified());
    // The screen: the first line and the reason line say that the line is not reached, with the number in mm; nothing says it passed.
    CHECK(Has(o.screen_lines.front(), "届いていない校正") && Has(o.screen_lines.front(), "約 0.11 mm") && !Has(o.screen_lines.front(), "未確認"));
    CHECK(HasLine(o.screen_lines, "細かいずれの線（約 0.11 mm）に届いていません（見本の継ぎ目で測れた最大は 0.25 mm）") && AllPlain(o.screen_lines));
    for (const auto& l : o.screen_lines) CHECK(!Has(l, "合格") && !Has(l, "保証") && !Has(l, "この校正は使えます"));
    // Confirmed only with the acknowledgement, like an unchecked one; the words say what was confirmed.
    const auto before = Snapshot(settings);
    CHECK(ConfirmRecalibration(o, settings, kHash, {}).reason == "not-acknowledged" && Snapshot(settings) == before);
    const auto done = ConfirmRecalibration(o, settings, kHash, {true});
    CHECK(done.written && done.unverified && Active(settings)->file_sha256 == done.revision_sha256);
    CHECK(Has(done.message, "細かいずれの線に届いていない校正として更新しました") && !Has(done.message, "未確認") && !Has(done.message, "合格"));
    // The record says the kind and the numbers that the person looked at, and reads back the same.
    {
        const auto text = ReadAll(o.staging_folder / "confirmation.json");
        const auto record = ParseRecalibrationConfirmation(text);
        CHECK(record && record->unverified && record->kind == RecalibrationUnverifiedKind::line_not_met && record->revision_sha256 == done.revision_sha256);
        CHECK(record && record->seam_maximum_px && *record->seam_maximum_px == 2.5 && record->seam_limit_px && *record->seam_limit_px == 1.1 && record->pitch_mm && *record->pitch_mm == 0.1);
        CHECK(Has(text, "\"unverifiedKind\":\"line-not-met\"") && Has(text, "\"unverified\":true") && text.size() < 1024 && PlainRecord(text));
    }
    // A stop line beside it: not usable, not confirmed.
    auto stopped = o;
    stopped.findings.push_back(RecalibrationFinding{FindingClass::rejected, "tilt-exceeded", {}});
    stopped.verdict = DecideVerdict(stopped.findings, request.unverified_policy, true);
    stopped.ready = stopped.verdict != RecalibrationVerdict::unusable;
    CHECK(stopped.verdict == RecalibrationVerdict::unusable && !stopped.ready);
    const auto copy = root / "settings-line-not-met-copy";
    CopyFolder(settings, copy);
    CHECK(!ConfirmRecalibration(stopped, copy, kHash, {true}).written);
}

// ---- 4. The command line ----
void CommandLine(const Pair& pair, const std::string& exe, bool on) {
    const auto wide = [](const fs::path& p) { return p.wstring(); };
    const auto settings = MakeSettings("settings-cli");
    const auto before = Snapshot(settings);
    const std::vector<std::wstring> good{L"--camera-a", wide(pair.frames.a), L"--camera-b", wide(pair.frames.b), L"--settings-folder", wide(settings), L"--staging", wide(root / "staging-cli")};
    // Parsing: the defaults are the owner's decisions; every mistake is refused.
    {
        const auto p = ParseRecalibrationArguments(good);
        CHECK(p.request && p.error.empty() && p.request->seam == kRecalibrationSeamPlacement && p.request->raster == kRecalibrationRasterPlacement && p.request->unverified_policy == kRecalibrationUnverifiedPolicy);
        auto more = good;
        for (const auto* part : {L"--seam", L"keep", L"--raster", L"keep", L"--unverified", L"refuse", L"--pair-id", L"pair-7", L"--measured-at", L"2000-02-03T04:05:06Z"}) more.emplace_back(part);
        const auto q = ParseRecalibrationArguments(more);
        CHECK(q.request && q.request->seam == rc::SeamPlacement::keep_previous && q.request->raster == rc::RasterPlacement::keep && q.request->unverified_policy == UnverifiedPolicy::refuse_to_confirm &&
            q.request->pair_id == "pair-7" && q.request->measured_at_utc == "2000-02-03T04:05:06Z");
        const std::vector<std::vector<std::wstring>> bad{
            {}, {L"--camera-a"}, {L"--camera-a", L"x"},
            {L"--camera-a", L"a", L"--camera-a", L"b", L"--camera-b", L"c", L"--settings-folder", L"d", L"--staging", L"e"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--unknown", L"x"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--seam", L"middle"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--raster", L"wide"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--unverified", L"maybe"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--pair-id", L"not a pair"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d", L"--measured-at", L"tomorrow"},
            {L"--camera-a", L"", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d"},
            // A value that is the next flag (a forgotten value) is refused, not taken as a path.
            {L"--camera-a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"d"},
            {L"--camera-a", L"a", L"--camera-b", L"b", L"--settings-folder", L"c", L"--staging", L"--seam", L"keep"},
        };
        for (const auto& args : bad) {
            const auto refused = ParseRecalibrationArguments(args);
            CHECK(!refused.request && !refused.error.empty());
            std::ostringstream out;
            CHECK(RunRecalibrationCommand(args, out, kHash, kNow) == 2 && Has(out.str(), "recalibration_done=0") && Has(out.str(), "settings_written=0") && Has(out.str(), "usage: StillReview --recalibrate-from-pair"));
        }
    }
    {   // The pair on the mat alone: both flags or neither; the identity and the time only with them.
        const std::vector<std::wstring> mat_flags{L"--mat-camera-a", L"m-a.jpg", L"--mat-camera-b", L"m-b.jpg"};
        auto with = good;
        for (const auto& part : mat_flags) with.push_back(part);
        const auto p = ParseRecalibrationArguments(with);
        CHECK(p.request && p.request->mat_pair && p.request->mat_pair->original_a == fs::path(L"m-a.jpg") && p.request->mat_pair->original_b == fs::path(L"m-b.jpg") &&
            p.request->mat_pair->pair_id.empty() && p.request->mat_pair->measured_at_utc.empty());
        auto with_more = with;
        for (const auto* part : {L"--mat-pair-id", L"pair-8", L"--mat-measured-at", L"2000-02-03T04:05:07Z"}) with_more.emplace_back(part);
        const auto q = ParseRecalibrationArguments(with_more);
        CHECK(q.request && q.request->mat_pair && q.request->mat_pair->pair_id == "pair-8" && q.request->mat_pair->measured_at_utc == "2000-02-03T04:05:07Z" &&
            q.request->pair_id.empty() && q.request->measured_at_utc.empty());
        CHECK(ParseRecalibrationArguments(good).request && !ParseRecalibrationArguments(good).request->mat_pair);
        const auto plus = [&](std::initializer_list<const wchar_t*> more) { auto args = good; for (const auto* part : more) args.emplace_back(part); return args; };
        const std::vector<std::vector<std::wstring>> bad{
            plus({L"--mat-camera-a", L"m-a.jpg"}), plus({L"--mat-camera-b", L"m-b.jpg"}),
            plus({L"--mat-pair-id", L"pair-8"}), plus({L"--mat-measured-at", L"2000-02-03T04:05:07Z"}),
            plus({L"--mat-camera-a", L"m-a.jpg", L"--mat-camera-a", L"x.jpg", L"--mat-camera-b", L"m-b.jpg"}),
            plus({L"--mat-camera-a", L"m-a.jpg", L"--mat-camera-b", L"m-b.jpg", L"--mat-pair-id", L"not a pair"}),
            plus({L"--mat-camera-a", L"m-a.jpg", L"--mat-camera-b", L"m-b.jpg", L"--mat-measured-at", L"tomorrow"}),
            plus({L"--mat-camera-a", L"", L"--mat-camera-b", L"m-b.jpg"}),
            plus({L"--mat-camera-a", L"--mat-camera-b", L"m-b.jpg"}),
        };
        for (const auto& args : bad) {
            const auto refused = ParseRecalibrationArguments(args);
            CHECK(!refused.request && !refused.error.empty());
            std::ostringstream out;
            CHECK(RunRecalibrationCommand(args, out, kHash, kNow) == 2 && Has(out.str(), "settings_written=0") && Has(out.str(), "--mat-camera-a <jpg>"));
        }
        // A run: the entrance has no grid measurement of its own, so the job stops with its own code and the record holds no reading.
        const auto mat = MakeMatOnlyPair("mat-cli");
        auto args = good;
        args[7] = wide(root / "staging-cli-mat-unavailable");
        for (const auto& part : {std::wstring(L"--mat-camera-a"), wide(mat.frames.a), std::wstring(L"--mat-camera-b"), wide(mat.frames.b)}) args.push_back(part);
        std::ostringstream out;
        CHECK(RunRecalibrationCommand(args, out, kHash, kNow) == 1 && Has(out.str(), "finding class=no-candidate code=mat-grid-unavailable") && Has(out.str(), "verdict=unusable"));
        CHECK(Plain(out.str()) && !Has(out.str(), "recalibration_mat_grid") && Snapshot(settings) == before);
        // With a measurement given (the way a test or a linked caller does): both cameras are measured and put in the log, and the run ends there with exit code 1.
        GridCalls calls;
        args[7] = wide(root / "staging-cli-mat-measured");
        std::ostringstream measured;
        CHECK(RunRecalibrationCommand(args, measured, kHash, kNow, GridComputation(Fake::ready, calls)) == 1 && calls.aliases.size() == 2);
        CHECK(Has(measured.str(), "finding class=rejected code=profile-invalid") && Has(measured.str(), "log recalibration_mat_grid camera=a measured=1") &&
            Has(measured.str(), "log recalibration_mat_grid camera=b measured=1") && Plain(measured.str()) && Snapshot(settings) == before);
    }
    // A run: a calibration that could not be checked ends with exit code 3 (a person would confirm it after the warning), and says so.
    {
        std::ostringstream out;
        const auto code = RunRecalibrationCommand(good, out, kHash, kNow, FakeComputation(Fake::ready));
        const auto text = out.str();
        CHECK(code == 3);
        CHECK(Has(text, "recalibration_done=1 verdict=usable-unverified unverified=1 confirmed=0 camera_operations=0 settings_written=0"));
        CHECK(Has(text, "finding class=unverified code=gate-") && Has(text, "gate state=") && Has(text, "motion right_mm=") && Has(text, "screen この校正は使えます") == false);
        CHECK(Has(text, "wide determined=1 reason=none tiles_agreed=21 correspondences=14 tx_mm=30 ty_mm=-1.7 rz_deg=0.8 residual_rms_mm=1.25"));
        CHECK(Has(text, "fine_fit_raster width_px=1800 height_px=1600 top_mm=100 bottom_mm=260"));
        CHECK(Has(text, "raster_height_px=1600->1600 raster_top_mm=100->100 raster_bottom_mm=260->260") && !Has(text, "start_motion") && !Has(text, "target_cover_shortfall"));
        CHECK(Has(text, "screen 未確認の校正です"));
        CHECK(Plain(text) && !Has(text, "staging-cli") && !Has(text, "pair-0042"));
        CHECK(Snapshot(settings) == before && fs::exists(root / "staging-cli" / "recalibration-report.json"));
    }
    {   // Refused by the computation: exit code 1. A staging folder that exists: also 1, and nothing in it is touched.
        auto args = good;
        args[7] = wide(root / "staging-cli-2");
        std::ostringstream out;
        CHECK(RunRecalibrationCommand(args, out, kHash, kNow, FakeComputation(Fake::no_overlap)) == 1 && Has(out.str(), "verdict=unusable") && Has(out.str(), "finding class=no-candidate code=no-overlap"));
        std::ostringstream again;
        CHECK(RunRecalibrationCommand(args, again, kHash, kNow, FakeComputation(Fake::no_overlap)) == 1 && Has(again.str(), "code=staging-exists"));
        CHECK(Snapshot(settings) == before && Plain(out.str()) && Plain(again.str()));
    }
    // StillReview itself: with the option on it has the entrance (wrong arguments are refused with the usage and code 2, without a window);
    // with the option off the command is unknown to it (not run here: an unknown command ends in a message box).
    if (on) {
        const auto out_file = root / "exe-out.txt";
        const std::string command = "\"\"" + exe + "\" --recalibrate-from-pair > \"" + out_file.string() + "\" 2>&1\"";
        const int code = std::system(command.c_str());
        const auto text = ReadAll(out_file);
        CHECK(code == 2 && Has(text, "recalibration_done=0") && Has(text, "usage: StillReview --recalibrate-from-pair"));
    } else {
        std::cout << "note: StillReview was built without A0_BUILD_WPD_RECALIBRATION; its entrance is absent and was not run\n";
    }
}

// ---- 5. (not run by ctest) the whole path with the real computation, both cameras moved ----
struct Texture {
    static constexpr double kLeft = -30, kTop = -30;
    struct Octave {double spacing, amplitude; int columns, rows; std::vector<float> nodes;};
    std::vector<Octave> octaves;
    explicit Texture(std::uint64_t seed) {
        const double widths[]{10.0, 4.0, 1.6};
        const double amplitudes[]{70.0, 55.0, 45.0};
        std::uint64_t state = seed;
        const auto next = [&] { state += 0x9e3779b97f4a7c15ull; std::uint64_t z = state; z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull; z = (z ^ (z >> 27)) * 0x94d049bb133111ebull; z ^= z >> 31; return z; };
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
            const auto node = [&](int cx, int cy) { return static_cast<double>(o.nodes[static_cast<std::size_t>(cy) * static_cast<std::size_t>(o.columns) + static_cast<std::size_t>(cx)]); };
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
    for (unsigned w = 0; w < 2; ++w) threads.emplace_back([&, w] {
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
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) r[static_cast<std::size_t>(3 * i + j)] += a[static_cast<std::size_t>(3 * i + k)] * b[static_cast<std::size_t>(3 * k + j)];
    return r;
}
// A moved by `a_mm` and B by `b_mm` along the sheet's x: the drawing is seen at other places by both, and A is no longer where the profile has it.
void BothMoved(double a_mm, double b_mm) {
    const Texture paper(7919317);
    const render::Matrix3 a0{10, 0, 100, 0, 10, 100, 0, 0, 1}, b0{10, 0, -5660, 0, 10, 100, 0, 0, 1};
    const auto moved = [](double mm) { return render::Matrix3{1, 0, -mm, 0, 1, 0, 0, 0, 1}; };
    const auto began = std::chrono::steady_clock::now();
    const auto dir = NewFolder("both-moved");
    const auto frames = ps::WriteFrames(dir, RenderFrame(Multiply(a0, moved(a_mm)), paper), RenderFrame(Multiply(b0, moved(b_mm)), paper));
    const auto settings = MakeSettings("settings-both-moved");
    const auto before = Snapshot(settings);
    Pair pair{frames, {}, {}};
    auto request = Request(settings, pair, "staging-both-moved", RecalibrationComputation{});
    request.thread_count = 4;
    request.on_stage = [&](RecalibrationStage s, double seconds) { std::cerr << "  stage " << RecalibrationStageCode(s) << " at " << seconds << " s\n"; };
    const auto o = RunRecalibrationJob(request);
    std::cerr << "both moved (A " << a_mm << " mm, B " << b_mm << " mm): " << Since(began) << " s, verdict " << RecalibrationVerdictCode(o.verdict) << '\n';
    for (const auto& l : o.screen_lines) std::cerr << "  " << l << '\n';
    for (const auto& f : o.findings) std::cerr << "  finding " << FindingClassCode(f.klass) << ' ' << f.code << ' ' << f.reason << '\n';
    CHECK(o.ready && o.candidate.has_value() && Snapshot(settings) == before);
    // The place of B against A is what changed: b - a, to the right.
    CHECK(o.facts.display.has_motion && std::abs(o.facts.display.motion.camera_motion_mm.x - (b_mm - a_mm)) < 1.0 && std::abs(o.facts.display.motion.camera_motion_mm.y) < 1.0);
    CHECK(HasLine(o.screen_lines, "図面の右へ約"));
    CHECK(o.verdict == RecalibrationVerdict::usable);
    CHECK(o.facts.gate.known && o.facts.gate.state == gate::GateState::pass && o.findings.empty());
    const auto r = ConfirmRecalibration(o, settings, kHash, {});
    CHECK(r.written && !r.unverified && Active(settings)->condition.revision.sequence == 2);
}

// ---- The mat path through the job, on rendered pictures: the job and the computation called directly make the same bytes ----
// The paper is a texture seen by both cameras (camera A moved 20 mm and camera B 50 mm, as the path of one camera's whole-job test does), the pictures are the JPEGs that
// the job reads, and the readings of the mat's grid are exact for those two cameras. Not run by ctest.
std::array<rc::MatGridReading, 2> ExactReadings(const std::array<render::Matrix3, 2>& truth) {
    const auto parent = RigProfileV2::Parse(RigText()).ValidateCalibrationForEvaluation(Raster(), render::Resampling::bilinear);
    const std::array<const render::CameraProjection*, 2> cameras{&parent.camera_a, &parent.camera_b};
    // The mat as the scenes of the stage's own tests draw it: a square cell, a small turn, the cameras' own numbering of its grid.
    constexpr double kCell = 10.2, kTurn = 0.3;
    const double angle = kTurn * std::numbers::pi / 180.0, c = kCell * std::cos(angle), s = kCell * std::sin(angle);
    const render::Matrix3 lattice_to_drawing{c, -s, -95.3, s, c, 12.7, 0, 0, 1};
    const auto own_to_mat = [](int turns, int sx, int sy) {
        static constexpr int cs[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
        return render::Matrix3{static_cast<double>(cs[turns][0]), -static_cast<double>(cs[turns][1]), static_cast<double>(sx), static_cast<double>(cs[turns][1]), static_cast<double>(cs[turns][0]), static_cast<double>(sy), 0, 0, 1};
    };
    const std::array<render::Matrix3, 2> labels{own_to_mat(0, 3, -2), own_to_mat(1, 13, -21)};
    std::array<rc::MatGridReading, 2> readings;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& k = cameras[i]->intrinsics;
        const render::Matrix3 k_matrix{k.fx_pixels, 0, k.cx_pixels, 0, k.fy_pixels, k.cy_pixels, 0, 0, 1};
        auto normalised = truth[i];
        for (auto& v : normalised) v /= truth[i][8];
        auto& r = readings[i];
        r.measured = true;
        r.lattice_to_plane = Multiply(render::Invert(k_matrix), Multiply(normalised, Multiply(lattice_to_drawing, labels[i])));
        r.method_spread_deg = 0.1; r.tilt_deg = 1.0; r.tilt_deg_by_method = {1.0, 1.0, 1.0};
        r.fit = rc::ProfileFit{0.3 + 0.1 * static_cast<double>(i), 0.6 + 0.1 * static_cast<double>(i), static_cast<unsigned>(500 - 100 * i)};
        r.visible_fraction = 0.7; r.lines = {20, 20};
        for (int a = -140; a <= 140; ++a)
            for (int b = -140; b <= 140; ++b) {
                const auto plane = Project(r.lattice_to_plane, {static_cast<double>(a), static_cast<double>(b)});
                const double px = k.fx_pixels * plane.x + k.cx_pixels, py = k.fy_pixels * plane.y + k.cy_pixels;
                if (px < 5 || py < 5 || px > static_cast<double>(ps::kWidth) - 6 || py > static_cast<double>(ps::kHeight) - 6) continue;
                r.nodes.push_back(rc::mat::IntersectionNode{a, b, rc::mat::Point{plane.x, plane.y}});
            }
    }
    return readings;
}
void MatWholeJob() {
    const Texture paper(7919317);
    const render::Matrix3 a0{10, 0, 100, 0, 10, 100, 0, 0, 1}, b0{10, 0, -5660, 0, 10, 100, 0, 0, 1};
    const auto moved = [](double mm) { return render::Matrix3{1, 0, -mm, 0, 1, 0, 0, 0, 1}; };
    const std::array<render::Matrix3, 2> truth{Multiply(a0, moved(20)), Multiply(b0, moved(50))};
    const auto began = std::chrono::steady_clock::now();
    const auto dir = NewFolder("mat-whole-job");
    const auto drawing = ps::WriteFrames(dir, RenderFrame(truth[0], paper), RenderFrame(truth[1], paper));
    const auto mat = MakeMatOnlyPair("mat-whole-job-mat");
    const auto settings = MakeSettings("settings-mat-whole-job", 0.5);   // the check's line is 0.5 px: the estimator keeps about a tenth of a pixel of its own bias on an exact geometry
    const auto before = Snapshot(settings);
    Pair pair{drawing, {}, {}};
    const auto readings = ExactReadings(truth);
    // The job.
    GridCalls calls;
    auto request = MatRequest(settings, pair, mat, "staging-mat-whole-job", RecalibrationComputation{});
    request.thread_count = 4;
    request.computation.measure_grid = [&](const render::BgrImage&, std::string_view alias, const render::CameraProjection&) { calls.aliases.emplace_back(alias); return readings[alias == "CAM-A" ? 0 : 1]; };
    request.on_stage = [&](RecalibrationStage s, double seconds) { std::cerr << "  stage " << RecalibrationStageCode(s) << " at " << seconds << " s\n"; };
    const auto o = RunRecalibrationJob(request);
    std::cerr << "mat whole job: " << Since(began) << " s, verdict " << RecalibrationVerdictCode(o.verdict) << '\n';
    for (const auto& l : o.screen_lines) std::cerr << "  " << l << '\n';
    for (const auto& f : o.findings) std::cerr << "  finding " << FindingClassCode(f.klass) << ' ' << f.code << ' ' << f.reason << '\n';
    CHECK(calls.aliases.size() == 2 && o.candidate.has_value() && Snapshot(settings) == before);
    // The computation called directly, with the inputs that the job gives it: the pictures that the job read (the JPEGs), the condition in force, the profile's bytes.
    const auto active = Active(settings);
    const auto bytes_of = [](const fs::path& file) { const auto text = ReadAll(file); return std::vector<std::uint8_t>(text.begin(), text.end()); };
    auto image_a = recalibration_job_detail::DecodeJpegBytes(bytes_of(drawing.a));
    auto image_b = recalibration_job_detail::DecodeJpegBytes(bytes_of(drawing.b));
    rc::Inputs in;
    in.camera_a = &image_a; in.camera_b = &image_b;
    in.active = active->condition; in.active_sha256 = active->file_sha256;
    in.profile_bytes = ReadAll(settings / active->condition.source.profile_file);
    in.layer_two = m2e::LayerTwoStrainDesignV3{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px, m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
    in.pair_id = "pair-0042"; in.original_a_sha256 = HashOf(ReadAll(drawing.a)); in.original_b_sha256 = HashOf(ReadAll(drawing.b)); in.measured_at_utc = kMeasuredAt;
    in.hash = kHash; in.design = cr::kRegistrationDesignDraft; in.thread_count = 4; in.now = kNow;
    const auto pure = rc::ProposeRecalibrationFromMat(in, readings, {HashOf(ReadAll(mat.frames.a)), HashOf(ReadAll(mat.frames.b))}, active->condition.raster.region_um.bottom);
    CHECK(pure.candidate.has_value());
    if (!o.candidate || !pure.candidate) return;
    CHECK(ReadAll(request.staging_folder / "candidate-profile.json") == pure.candidate->profile_bytes);
    CHECK(ReadAll(request.staging_folder / "candidate-revision.json") == pure.candidate->text);
    CHECK(ReadAll(request.staging_folder / "estimate-record.json") == pure.estimate_record_text);
    CHECK(o.candidate->profile_bytes == pure.candidate->profile_bytes && o.candidate->text == pure.candidate->text && o.candidate->sha256 == pure.candidate->sha256);
    // What the job says of the check is what the computation says of it.
    CHECK(o.facts.creation_checked);
    // The profile names the photographs on the mat alone as its inputs, and the revision names the pair with the drawing.
    {
        const auto profile = Tree(o.candidate->profile_bytes);
        const auto& inputs = At(At(profile, "calibration"), "inputSha256");
        CHECK(At(inputs, "CAM-A").string == HashOf(ReadAll(mat.frames.a)) && At(inputs, "CAM-B").string == HashOf(ReadAll(mat.frames.b)));
        CHECK(o.candidate->condition.revision.change.pair_id == std::string("pair-0042"));
    }
    // The settings are kept as they were, and a confirmation writes the candidate (the revision in force is then the candidate's).
    if (o.ready) {
        const auto confirmed = ConfirmRecalibration(o, settings, kHash, RecalibrationConfirmOptions{true});
        CHECK(confirmed.written && Active(settings)->condition.revision.sequence == 2);
    }
}


// The report says whether the sample's capture applied a registration beyond the condition's ranges. The field is null when no sample was
// composed, and nothing else of the report, the verdict or the findings depends on it.
void BeyondEnvelopeInTheReport(const Pair& pair) {
    using recalibration_job_detail::ReportInput;
    using recalibration_job_detail::ReportJson;
    // The writer alone: not composed, not applied, applied. Taking the field out of the text leaves the same report in all three.
    {
        RecalibrationJobOutcome outcome;
        ReportInput in;
        in.outcome = &outcome;
        const auto without = [](std::string text) {
            const auto from = text.find(",\"beyondEnvelopeApplied\":");
            if (from == std::string::npos) return text;
            const auto to = text.find_first_of(",}", from + 1);
            text.erase(from, to - from);
            return text;
        };
        std::vector<std::string> reduced;
        for (const auto value : {std::optional<bool>{}, std::optional<bool>{false}, std::optional<bool>{true}}) {
            in.sample_beyond_envelope_applied = value;
            const auto text = ReportJson(in);
            const auto report = Tree(text);
            const auto& applied = At(At(report, "sample"), "beyondEnvelopeApplied");
            if (!value) CHECK(IsNull(applied));
            else CHECK(applied.kind == json::JsonKind::boolean && applied.boolean == *value);
            CHECK(!Has(without(text), "beyondEnvelopeApplied"));
            reduced.push_back(without(text));
        }
        CHECK(reduced[0] == reduced[1] && reduced[1] == reduced[2]);
        // The field stands in the sample's object, after the members that were there.
        in.sample_beyond_envelope_applied = true;
        const auto text = ReportJson(in);
        CHECK(InOrder(text, {"\"sample\":{\"gateKnown\":", "\"beyondEnvelopeApplied\":true}", "\"display\":"}));
    }
    // Through the job: the sample of the stand-in's candidate is a flat sheet, which the capture registers inside the ranges: the field is false,
    // the log line of the capture says the same, and a job with no sample says null.
    {
        const auto settings = MakeSettings("settings-beyond");
        const auto request = Request(settings, pair, "staging-beyond", FakeComputation(Fake::ready));
        const auto o = RunRecalibrationJob(request);
        const auto report = Tree(ReadAll(request.staging_folder / "recalibration-report.json"));
        const auto& applied = At(At(report, "sample"), "beyondEnvelopeApplied");
        CHECK(o.facts.gate.known && applied.kind == json::JsonKind::boolean && !applied.boolean);
        CHECK(HasLine(o.log_lines, "beyond_envelope_applied=0"));
        CHECK(o.verdict == RecalibrationVerdict::usable_unverified && At(report, "verdict").string == "usable-unverified");
    }
    {
        const auto settings = MakeSettings("settings-beyond-none");
        const auto request = Request(settings, pair, "staging-beyond-none", FakeComputation(Fake::check_failed));
        const auto o = RunRecalibrationJob(request);
        const auto report = Tree(ReadAll(request.staging_folder / "recalibration-report.json"));
        CHECK(!o.facts.gate.known && !o.candidate && IsNull(At(At(report, "sample"), "beyondEnvelopeApplied")));
        CHECK(!HasLine(o.log_lines, "beyond_envelope_applied="));
    }
}

// The diagnostics of the check on the new profile reach the report and the log as the computation left them: a stand-in leaves a value of its
// own in every field. Where the estimate did not carry the number of outer iterations, the report says null and the log a dash.
void VerificationDiagnosticsInTheReport(const Pair& pair) {
    {
        const auto settings = MakeSettings("settings-diagnostics");
        auto stand_in = FakeComputation(Fake::ready);
        const auto inner = stand_in.propose;
        stand_in.propose = [inner](const rc::Inputs& in) {
            auto p = inner(in);
            auto& v = p.verification;
            v.evidence.outer_iterations = 4;
            v.converged = true;
            v.last_change_px = 0.015625;
            v.change_history_px = {0.5, 0.25, 0.0625, 0.015625};
            v.second_start = cr::RegistrationDiagnostics::SecondStart::agreed;
            v.second_start_difference_px = 0.375;
            v.fit_window = cr::FitWindow{true, 12.5, 20.25, 40.0, 60.5, true, false, 321, 17};
            v.evidence.anchor_blocks = 7;
            v.evidence.unique_blocks = 11;
            v.evidence.consistent_blocks = 9;
            v.evidence.consistent_anchor_blocks = 6;
            v.evidence.rival_anchor_support = 2;
            return p;
        };
        const auto request = Request(settings, pair, "staging-diagnostics", stand_in);
        const auto o = RunRecalibrationJob(request);
        const auto report = Tree(ReadAll(request.staging_folder / "recalibration-report.json"));
        const auto& verification = At(report, "verification");
        CHECK(At(verification, "performed").boolean && At(verification, "diagnostics").kind == json::JsonKind::object);
        const auto& d = At(verification, "diagnostics");
        CHECK(d.object.size() == 7);
        CHECK(NumberOf(At(d, "outerIterations")) == 4 && At(d, "converged").boolean && NumberOf(At(d, "lastChangePx")) == 0.015625);
        const auto& history = At(d, "changeHistoryPx");
        CHECK(history.kind == json::JsonKind::array && history.array.size() == 4 && NumberOf(history.array[0]) == 0.5 && NumberOf(history.array[1]) == 0.25 &&
              NumberOf(history.array[2]) == 0.0625 && NumberOf(history.array[3]) == 0.015625);
        CHECK(At(d, "secondStart").string == std::string(cr::SecondStartCode(cr::RegistrationDiagnostics::SecondStart::agreed)) && NumberOf(At(d, "secondStartDifferencePx")) == 0.375);
        const auto& w = At(d, "fitWindow");
        CHECK(w.object.size() == 9 && At(w, "grown").boolean && NumberOf(At(w, "leftPx")) == 12.5 && NumberOf(At(w, "rightPx")) == 20.25 && NumberOf(At(w, "leftAvailablePx")) == 40 &&
              NumberOf(At(w, "rightAvailablePx")) == 60.5 && At(w, "leftCut").boolean && !At(w, "rightCut").boolean && NumberOf(At(w, "corePoints")) == 321 && NumberOf(At(w, "refusedPoints")) == 17);
        // The members that were there are where they were, and the new object stands at the end of the verification.
        const auto text = ReadAll(request.staging_folder / "recalibration-report.json");
        CHECK(InOrder(text, {"\"verification\":{\"performed\":", "\"seamDisplacementPx\":", "\"limitPx\":", "\"passed\":", "\"diagnostics\":{\"outerIterations\":4,", "\"sample\":"}));
        CHECK(HasLine(o.log_lines, "recalibration_verification state=verified passed=1 "));
        CHECK(HasLine(o.log_lines, " outer_iterations=4 converged=1 last_change_px=0.015625 change_history_px=0.5;0.25;0.0625;0.015625 second_start=" +
              std::string(cr::SecondStartCode(cr::RegistrationDiagnostics::SecondStart::agreed)) + " second_start_difference_px=0.375 fit_window_grown=1"));
        // The block counts that the classification read follow on the same line. The sample's counts have a line of their own, when a sample was composed.
        CHECK(HasLine(o.log_lines, " fit_window_grown=1 anchor_blocks=7 unique_blocks=11 consistent_blocks=9 consistent_anchor_blocks=6 rival_anchor_support=2"));
        CHECK(o.facts.gate.known == HasLine(o.log_lines, "recalibration_sample_evidence anchor_blocks="));
        CHECK(AllPlain(o.log_lines) && PlainRecord(text));
        // The verdict and the findings do not depend on the diagnostics: the same job without them says the same.
        const auto plain = RunRecalibrationJob(Request(MakeSettings("settings-diagnostics-plain"), pair, "staging-diagnostics-plain", FakeComputation(Fake::ready)));
        CHECK(plain.verdict == o.verdict && plain.findings.size() == o.findings.size());
    }
    {
        // The estimate did not carry the iterations (the defaults): null, a dash, and the other fields as they were left.
        const auto settings = MakeSettings("settings-diagnostics-default");
        const auto request = Request(settings, pair, "staging-diagnostics-default", FakeComputation(Fake::ready));
        const auto o = RunRecalibrationJob(request);
        const auto report = Tree(ReadAll(request.staging_folder / "recalibration-report.json"));
        const auto& d = At(At(report, "verification"), "diagnostics");
        CHECK(IsNull(At(d, "outerIterations")) && !At(d, "converged").boolean && NumberOf(At(d, "lastChangePx")) == 0 && At(d, "changeHistoryPx").array.empty());
        CHECK(At(d, "secondStart").string == std::string(cr::SecondStartCode(cr::RegistrationDiagnostics::SecondStart::not_run)));
        CHECK(HasLine(o.log_lines, " outer_iterations=- converged=0 last_change_px=0 change_history_px= second_start="));
    }
    {
        // No check was made (the computation stopped before it): no verification object at all, no log line.
        const auto settings = MakeSettings("settings-diagnostics-none");
        const auto request = Request(settings, pair, "staging-diagnostics-none", FakeComputation(Fake::no_overlap));
        const auto o = RunRecalibrationJob(request);
        const auto report = Tree(ReadAll(request.staging_folder / "recalibration-report.json"));
        CHECK(report.object.count("verification") == 0 && !HasLine(o.log_lines, "recalibration_verification"));
    }
}

// ---- The job core, with a sink of its own (recalibration_job_core.hpp) ----
// The record is kept in memory and every question that the job puts to the sink is counted, so the tests see what the core asks and
// what it never does: it makes no folder and no record file itself.
struct MemorySink final : RecalibrationRecordSink {
    fs::path review_folder;                 // the answer to SampleReviewFolder (the review writer writes the sample composite there)
    fs::path copies_folder;                 // where SampleOriginals puts the two copies when it does not refuse
    bool refuse_originals = false;
    bool staging_taken = false;             // CreateStaging says that the folder is there already
    bool throw_on_create = false;
    bool throw_on_write = false;
    int created = 0, originals_asked = 0, review_asked = 0;
    std::map<std::string, std::string> records;
    std::vector<std::string> log;
    bool CreateStaging() override {
        ++created;
        if (throw_on_create) throw std::runtime_error("the sink cannot make its folder");
        return !staging_taken;
    }
    void WriteRecord(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        if (throw_on_write) throw std::runtime_error("the sink cannot keep a record");
        const std::string key(name);
        if (records.count(key)) throw std::runtime_error("a record is not replaced");
        records[key] = std::string(bytes.begin(), bytes.end());
    }
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const fs::path& original_a, const fs::path& original_b) override {
        ++originals_asked;
        if (refuse_originals) return std::nullopt;
        const auto copy_a = copies_folder / recalibration_job_detail::CanonicalOriginalRelative(rc::kReferenceCamera);
        const auto copy_b = copies_folder / recalibration_job_detail::CanonicalOriginalRelative(rc::kTargetCamera);
        fs::create_directories(copy_a.parent_path());
        fs::create_directories(copy_b.parent_path());
        fs::copy_file(original_a, copy_a);
        fs::copy_file(original_b, copy_b);
        return RecalibrationSampleOriginals{copy_a, copy_b};
    }
    fs::path SampleReviewFolder() override { ++review_asked; return review_folder; }
    void Log(std::string line) override { log.push_back(std::move(line)); }
};

const char* const kCoreRecordNames[] = {"recalibration-report.json", "estimate-record.json", "candidate-profile.json", "candidate-revision.json"};

std::string FirstWord(const std::string& line) { return line.substr(0, line.find(' ')); }

void JobCore(const Pair& pair) {
    const auto settings = MakeSettings("settings-core");
    const auto before = Snapshot(settings);
    {   // The same job through the core with a sink of its own and through the window's RunRecalibrationJob: the same outcome and the same
        // record bytes. The core made nothing at the place that the request names, and its log lines went to the sink.
        MemorySink sink;
        sink.review_folder = root / "core-review-a";
        auto request = Request(settings, pair, "core-record-a", FakeComputation(Fake::ready));
        const auto core = RunRecalibrationJobCore(request, sink);
        CHECK(core.candidate.has_value() && core.log_lines.empty() && !core.screen_lines.empty());
        CHECK(sink.created == 1 && sink.originals_asked == 0 && sink.review_asked == 1);
        for (const char* name : kCoreRecordNames) CHECK(sink.records.count(name) == 1);
        CHECK(!fs::exists(request.staging_folder) && Snapshot(settings) == before);
        CHECK(fs::exists(sink.review_folder / "uncalibrated-review.json") && fs::exists(sink.review_folder / "uncalibrated-review.jpg"));
        CHECK(HasLine(sink.log, "recalibration_stage name=sample") && HasLine(sink.log, "recalibration_verdict verdict=") && AllPlain(sink.log));
        CHECK(sink.records.count("recalibration-report.json") == 1 && PlainRecord(sink.records["recalibration-report.json"]));
        if (core.candidate) {
            const auto& c = *core.candidate;
            CHECK(HashOf(sink.records["estimate-record.json"]) == c.condition.revision.change.report_sha256.value_or("") && sink.records["candidate-profile.json"] == c.profile_bytes &&
                sink.records["candidate-revision.json"] == c.text);
        }

        auto window_request = Request(settings, pair, "core-record-window", FakeComputation(Fake::ready));
        const auto window = RunRecalibrationJob(window_request);
        CHECK(window.verdict == core.verdict && window.ready == core.ready && window.findings.size() == core.findings.size());
        for (std::size_t i = 0; i < std::min(window.findings.size(), core.findings.size()); ++i)
            CHECK(window.findings[i].code == core.findings[i].code && window.findings[i].klass == core.findings[i].klass && window.findings[i].reason == core.findings[i].reason);
        CHECK(window.screen_lines == core.screen_lines && window.pair_id == core.pair_id && window.sequence == core.sequence);
        for (const char* name : kCoreRecordNames) CHECK(ReadAll(window_request.staging_folder / name) == sink.records[name]);
        // The seam crops: both have them or neither, and the bytes agree.
        const bool window_crops = fs::exists(window_request.staging_folder / "seam-crops.png");
        CHECK(window_crops == (sink.records.count("seam-crops.png") == 1) && window_crops == window.seam_crops.has_value() && window_crops == core.seam_crops.has_value());
        if (window_crops && sink.records.count("seam-crops.png")) CHECK(ReadAll(window_request.staging_folder / "seam-crops.png") == sink.records["seam-crops.png"]);
        // The log lines are the same lines in the same order, with the seconds left out of the comparison.
        CHECK(window.log_lines.size() == sink.log.size());
        for (std::size_t i = 0; i < std::min(window.log_lines.size(), sink.log.size()); ++i) CHECK(FirstWord(window.log_lines[i]) == FirstWord(sink.log[i]));
    }
    {   // The originals are not named the way the review writer takes them, and the sink refuses: no sample is made, the job ends as a failed
        // sample (never usable), and nothing is copied. The record that was made before the sample is still kept.
        MemorySink sink;
        sink.review_folder = root / "core-review-c";
        sink.refuse_originals = true;
        auto request = Request(settings, pair, "core-record-c", FakeComputation(Fake::ready), true);
        const auto o = RunRecalibrationJobCore(request, sink);
        CHECK(sink.originals_asked == 1 && sink.review_asked == 0 && !fs::exists(sink.review_folder) && !fs::exists(request.staging_folder));
        CHECK(o.candidate.has_value() && !o.ready && o.verdict == RecalibrationVerdict::unusable && HasCode(o, "sample-failed") && OnlyClass(o, FindingClass::rejected));
        CHECK(o.thumbnail.bgr.empty() && !o.seam_crops && sink.records.count("seam-crops.png") == 0);
        CHECK(HasLine(sink.log, "recalibration_sample_originals refused=1") && AllPlain(sink.log));
        for (const char* name : kCoreRecordNames) CHECK(sink.records.count(name) == 1);
        const auto confirmed = ConfirmRecalibration(o, settings, kHash, {true});
        CHECK(!confirmed.written && confirmed.reason == "not-usable" && Snapshot(settings) == before);
    }
    {   // The same originals with a sink that gives the copies: the sample is made from them, and it is the sink that was asked.
        MemorySink sink;
        sink.review_folder = root / "core-review-d";
        sink.copies_folder = root / "core-copies-d";
        auto request = Request(settings, pair, "core-record-d", FakeComputation(Fake::ready), true);
        const auto o = RunRecalibrationJobCore(request, sink);
        CHECK(sink.originals_asked == 1 && sink.review_asked == 1 && !HasCode(o, "sample-failed") && o.candidate.has_value());
        CHECK(fs::exists(sink.copies_folder / "CAM-A" / "original.jpg") && fs::exists(sink.copies_folder / "CAM-B" / "original.jpg") && !fs::exists(request.staging_folder));
        CHECK(fs::exists(sink.review_folder / "uncalibrated-review.json"));
    }
    {   // A folder that is there already is refused, and nothing is kept. A sink that cannot make its folder, or cannot keep a record, ends the
        // job as an outcome (job-failed), not as an exception.
        MemorySink taken;
        taken.review_folder = root / "core-review-f";
        taken.staging_taken = true;
        const auto o = RunRecalibrationJobCore(Request(settings, pair, "core-record-f", FakeComputation(Fake::ready)), taken);
        CHECK(!o.ready && !o.candidate && HasCode(o, "staging-exists") && taken.created == 1 && taken.records.empty() && taken.review_asked == 0);
        MemorySink cannot_make;
        cannot_make.throw_on_create = true;
        const auto p = RunRecalibrationJobCore(Request(settings, pair, "core-record-g", FakeComputation(Fake::ready)), cannot_make);
        CHECK(!p.ready && HasCode(p, "job-failed") && cannot_make.records.empty() && HasLine(cannot_make.log, "recalibration_job_failure") && AllPlain(cannot_make.log));
        MemorySink cannot_write;
        cannot_write.review_folder = root / "core-review-h";
        cannot_write.throw_on_write = true;
        const auto q = RunRecalibrationJobCore(Request(settings, pair, "core-record-h", FakeComputation(Fake::ready)), cannot_write);
        CHECK(!q.ready && HasCode(q, "job-failed") && cannot_write.records.empty() && HasLine(cannot_write.log, "recalibration_report_written=0") && AllPlain(cannot_write.log));
    }
    {   // What is refused before the record is made never reaches the sink: the live view not stopped, a staging folder inside the settings, a
        // settings folder with no condition in force.
        MemorySink sink;
        auto running = Request(settings, pair, "core-record-i", FakeComputation(Fake::ready));
        running.live_view_stopped = false;
        const auto a = RunRecalibrationJobCore(running, sink);
        CHECK(!a.ready && HasCode(a, "live-not-stopped"));
        auto inside = Request(settings, pair, "core-record-j", FakeComputation(Fake::ready));
        inside.staging_folder = settings / "core-record-j";
        const auto b = RunRecalibrationJobCore(inside, sink);
        CHECK(!b.ready && HasCode(b, "staging-in-settings") && !fs::exists(inside.staging_folder));
        const auto empty = NewFolder("settings-core-empty");
        const auto c = RunRecalibrationJobCore(Request(empty, pair, "core-record-k", FakeComputation(Fake::ready)), sink);
        CHECK(!c.ready && HasCode(c, "no-v3-condition"));
        CHECK(sink.created == 0 && sink.records.empty() && sink.originals_asked == 0 && sink.review_asked == 0 && HasLine(sink.log, "recalibration_verdict verdict="));
        CHECK(Snapshot(settings) == before);
    }
    {   // A programming error still throws, as the window's RunRecalibrationJob does.
        MemorySink sink;
        auto request = Request(settings, pair, "core-record-l", FakeComputation(Fake::ready));
        request.hash = nullptr;
        bool threw = false;
        try { (void)RunRecalibrationJobCore(request, sink); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw && sink.created == 0 && sink.records.empty());
    }
}

// ---- The confirmation core, with a sink of its own (recalibration_confirm_core.hpp), and the mark of the calibration ----
// Every question that the confirmation puts to the sink is counted in order, so the tests see what it asks, in what order, and that a check
// that fails asks for no write. The sink reads a real settings folder (a copy) and writes nothing real: the record of what it was given is
// in its members.
struct ConfirmSink final : RecalibrationConfirmSink {
    fs::path settings;                      // the folder that ReadActiveRevision reads
    std::string profile_name;               // what PublishProfile answers (the candidate's own name), unless wrong_profile_name is set
    std::string wrong_profile_name;
    bool throw_read = false, refuse_mark = false, refuse_profile = false, refuse_revision = false;
    bool other_after = false;               // after the revision is placed, the read back finds another revision in force
    bool throw_record = false, no_record_place = false;
    std::vector<std::string> calls;
    std::string mark_name, profile_bytes;
    std::vector<std::uint8_t> mark_bytes, record_bytes;
    std::optional<m2e::FixedCompositeConditionV3> revision;
    std::optional<m2e::LoadedFixedCompositeConditionV3> published;
    std::optional<m2e::LoadedFixedCompositeConditionV3> ReadActiveRevision() override {
        calls.push_back("read");
        if (throw_read) throw std::runtime_error("the sink cannot read the revisions");
        if (published) return published;
        return Active(settings);
    }
    void PublishMark(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        calls.push_back("mark");
        if (refuse_mark) throw std::runtime_error("the sink cannot place the mark");
        mark_name = std::string(name);
        mark_bytes = bytes;
    }
    std::string PublishProfile(const std::string& bytes) override {
        calls.push_back("profile");
        if (refuse_profile) throw std::runtime_error("the sink cannot place the profile");
        profile_bytes = bytes;
        return wrong_profile_name.empty() ? profile_name : wrong_profile_name;
    }
    void PublishRevision(const m2e::FixedCompositeConditionV3& condition) override {
        calls.push_back("revision");
        if (refuse_revision) throw std::runtime_error("the sink cannot place the revision");
        revision = condition;
        auto loaded = Active(settings);
        if (!loaded) throw std::runtime_error("no revision to build the read back on");
        published.emplace(*loaded);
        published->condition = condition;
        published->file_sha256 = other_after ? std::string(64, '0') : HashOf(m2e::FormatFixedCompositeConditionV3(condition) + "\n");
    }
    bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes) override {
        calls.push_back("record");
        if (throw_record) throw std::runtime_error("the sink cannot keep the record");
        if (no_record_place) return false;
        record_bytes = bytes;
        return true;
    }
};
using Calls = std::vector<std::string>;
std::string Text(const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); }

// A source that answers from what the test gives it (the reader's decisions without a folder).
struct ScriptedSource final : RecalibrationMarkSource {
    std::vector<RecalibrationRevisionLink> chain;
    std::optional<std::string> mark_text;
    std::optional<bool> earlier;
    bool throw_chain = false, throw_mark = false, throw_earlier = false;
    std::vector<RecalibrationRevisionLink> ReadRevisionChain() override {
        if (throw_chain) throw std::runtime_error("the chain cannot be read");
        return chain;
    }
    std::optional<std::string> ReadMarkText(std::string_view) override {
        if (throw_mark) throw std::runtime_error("the mark cannot be read");
        return mark_text;
    }
    std::optional<bool> FindEarlierConfirmation(std::string_view) override {
        if (throw_earlier) throw std::runtime_error("the earlier record cannot be read");
        return earlier;
    }
};

RecalibrationRevisionLink Link(std::uint32_t sequence, const std::string& profile, m2e::FixedCompositeRevisionKind kind) {
    RecalibrationRevisionLink link;
    link.sequence = sequence;
    link.file_sha256 = std::string(64, static_cast<char>('0' + sequence));
    link.profile_sha256 = profile;
    link.kind = kind;
    return link;
}

void MarkFormat() {
    const std::string profile(64, 'a');
    const std::string other = profile.substr(0, 16) + std::string(48, 'b');   // the same 16 digits, another profile
    CHECK(kRecalibrationMarkFolderName == "wpd-recalibration-marks" && kRecalibrationMarkSchema == "a0.pair-recalibration-mark.v1" && kMaximumRecalibrationMarkBytes == 1024);
    CHECK(RecalibrationMarkFileName(profile) == std::optional<std::string>("aaaaaaaaaaaaaaaa.json"));
    CHECK(!RecalibrationMarkFileName(profile.substr(1)) && !RecalibrationMarkFileName(std::string(64, 'A')) && !RecalibrationMarkFileName(std::string(63, 'a') + "g") && !RecalibrationMarkFileName(""));
    // The bytes: three members, no time, no run, no machine, no path.
    CHECK(FormatRecalibrationMark(profile, RecalibrationUnverifiedKind::none) ==
        "{\"schemaVersion\":\"a0.pair-recalibration-mark.v1\",\"profileSha256\":\"" + profile + "\",\"unverifiedKind\":\"none\"}\n");
    CHECK(Has(FormatRecalibrationMark(profile, RecalibrationUnverifiedKind::unchecked), "\"unverifiedKind\":\"unchecked\""));
    CHECK(Has(FormatRecalibrationMark(profile, RecalibrationUnverifiedKind::line_not_met), "\"unverifiedKind\":\"line-not-met\""));
    for (const auto kind : {RecalibrationUnverifiedKind::none, RecalibrationUnverifiedKind::unchecked, RecalibrationUnverifiedKind::line_not_met}) {
        const auto text = FormatRecalibrationMark(profile, kind);
        CHECK(text.size() < kMaximumRecalibrationMarkBytes && PlainRecord(text) && ReadRecalibrationMarkRecord(text, profile) == std::optional<RecalibrationUnverifiedKind>(kind));
        CHECK(!ReadRecalibrationMarkRecord(text, other));   // names another profile
    }
    bool threw = false;
    try { (void)FormatRecalibrationMark("abc", RecalibrationUnverifiedKind::none); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
    // What a reader refuses: empty, cut short, another schema, an unknown kind, another layout, too long.
    const auto good = FormatRecalibrationMark(profile, RecalibrationUnverifiedKind::unchecked);
    auto replaced = [&](const std::string& from, const std::string& to) { auto t = good; t.replace(t.find(from), from.size(), to); return t; };
    CHECK(!ReadRecalibrationMarkRecord("", profile) && !ReadRecalibrationMarkRecord("{", profile) && !ReadRecalibrationMarkRecord(good.substr(0, good.size() / 2), profile));
    CHECK(!ReadRecalibrationMarkRecord(good.substr(0, good.size() - 1), profile) && !ReadRecalibrationMarkRecord(good + " ", profile) && !ReadRecalibrationMarkRecord(good + good, profile));
    CHECK(!ReadRecalibrationMarkRecord(replaced("mark.v1", "mark.v2"), profile) && !ReadRecalibrationMarkRecord(replaced("unchecked", "maybe"), profile));
    CHECK(!ReadRecalibrationMarkRecord(replaced("\"profileSha256\"", "\"profileSha256x\""), profile) && !ReadRecalibrationMarkRecord(replaced(",\"unverifiedKind\"", ", \"unverifiedKind\""), profile));
    CHECK(!ReadRecalibrationMarkRecord(good + std::string(kMaximumRecalibrationMarkBytes, ' '), profile));
    // The five states: the spelling of the agent's answers, and which ones count as unchecked.
    CHECK(RecalibrationMarkStateCode(RecalibrationMarkState::not_calibrated) == "notCalibrated" && RecalibrationMarkStateCode(RecalibrationMarkState::checked) == "checked" &&
        RecalibrationMarkStateCode(RecalibrationMarkState::unchecked) == "unchecked" && RecalibrationMarkStateCode(RecalibrationMarkState::line_not_met) == "lineNotMet" &&
        RecalibrationMarkStateCode(RecalibrationMarkState::unknown) == "unknown");
    CHECK(!RecalibrationMarkIsUnchecked(RecalibrationMarkState::not_calibrated) && !RecalibrationMarkIsUnchecked(RecalibrationMarkState::checked) &&
        RecalibrationMarkIsUnchecked(RecalibrationMarkState::unchecked) && RecalibrationMarkIsUnchecked(RecalibrationMarkState::line_not_met) && RecalibrationMarkIsUnchecked(RecalibrationMarkState::unknown));
    CHECK(RecalibrationMarkStateOfKind(RecalibrationUnverifiedKind::none) == RecalibrationMarkState::checked && RecalibrationMarkStateOfKind(RecalibrationUnverifiedKind::unchecked) == RecalibrationMarkState::unchecked &&
        RecalibrationMarkStateOfKind(RecalibrationUnverifiedKind::line_not_met) == RecalibrationMarkState::line_not_met);
}

// The decisions of the reader, from a source that the test scripts: no folder is read.
void MarkDecisions() {
    using K = m2e::FixedCompositeRevisionKind;
    const std::string p0(64, 'a'), p1(64, 'b');
    const auto mark = [&](RecalibrationUnverifiedKind kind) { return FormatRecalibrationMark(p1, kind); };
    {   // No revision: not a calibration of ours. A chain that cannot be read is unknown, never checked.
        ScriptedSource s;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::not_calibrated);
        s.throw_chain = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
    }
    {   // A profile that a technician made: no mark is looked for, whatever the other answers say.
        ScriptedSource s;
        s.chain = {Link(1, p0, K::created)};
        s.mark_text = mark(RecalibrationUnverifiedKind::unchecked);
        s.earlier = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::not_calibrated);
        s.chain = {Link(1, p0, K::migrated_from_v2), Link(2, p0, K::manual_adjustment)};
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::not_calibrated);
    }
    {   // The mark of the profile: its kind is the answer, and a revision that keeps the profile keeps the answer.
        ScriptedSource s;
        s.chain = {Link(1, p0, K::created), Link(2, p1, K::recalibrated)};
        for (const auto [kind, state] : {std::pair{RecalibrationUnverifiedKind::none, RecalibrationMarkState::checked}, std::pair{RecalibrationUnverifiedKind::unchecked, RecalibrationMarkState::unchecked},
                std::pair{RecalibrationUnverifiedKind::line_not_met, RecalibrationMarkState::line_not_met}}) {
            s.mark_text = mark(kind);
            s.chain.resize(2);
            CHECK(ReadRecalibrationMark(s) == state);
            for (const auto change : {K::manual_adjustment, K::values, K::saved_estimate, K::rollback}) {
                s.chain.push_back(Link(static_cast<std::uint32_t>(s.chain.size() + 1), p1, change));
                CHECK(ReadRecalibrationMark(s) == state);
            }
        }
        // The mark that is found wins over an earlier record that says the opposite.
        s.chain.resize(2);
        s.mark_text = mark(RecalibrationUnverifiedKind::none);
        s.earlier = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::checked);
    }
    {   // No mark, a mark that cannot be read, or a mark that is not the format: the earlier record, and then unknown.
        ScriptedSource s;
        s.chain = {Link(1, p0, K::created), Link(2, p1, K::recalibrated), Link(3, p1, K::manual_adjustment)};
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
        s.earlier = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unchecked);
        s.earlier = false;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::checked);
        s.mark_text = "{";
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::checked);
        s.earlier.reset();
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
        s.mark_text = FormatRecalibrationMark(p0, RecalibrationUnverifiedKind::none);   // a mark of another profile
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
        s.mark_text = mark(RecalibrationUnverifiedKind::none);
        s.throw_mark = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
        s.earlier = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unchecked);
        s.throw_earlier = true;
        CHECK(ReadRecalibrationMark(s) == RecalibrationMarkState::unknown);
        // Whatever fails, the answer is on the side of "unchecked".
        CHECK(RecalibrationMarkIsUnchecked(ReadRecalibrationMark(s)));
    }
    {   // The earlier record is asked about the revision that first had the profile (not the one in force).
        struct Asked final : RecalibrationMarkSource {
            std::string asked;
            std::vector<RecalibrationRevisionLink> ReadRevisionChain() override {
                return {Link(1, std::string(64, 'a'), m2e::FixedCompositeRevisionKind::created), Link(2, std::string(64, 'b'), m2e::FixedCompositeRevisionKind::recalibrated),
                    Link(3, std::string(64, 'b'), m2e::FixedCompositeRevisionKind::manual_adjustment)};
            }
            std::optional<std::string> ReadMarkText(std::string_view) override { return std::nullopt; }
            std::optional<bool> FindEarlierConfirmation(std::string_view revision) override { asked = std::string(revision); return std::nullopt; }
        } asked;
        CHECK(ReadRecalibrationMark(asked) == RecalibrationMarkState::unknown && asked.asked == std::string(64, '2'));
    }
}

void ConfirmCore(const Pair& pair) {
    const auto settings = MakeSettings("settings-confirm");
    const auto before = Snapshot(settings);
    auto request = Request(settings, pair, "confirm-record", FakeComputation(Fake::ready));
    const auto o = RunRecalibrationJob(request);
    CHECK(o.candidate.has_value() && o.verdict == RecalibrationVerdict::usable_unverified && o.ready);
    if (!o.candidate) return;
    const auto& c = *o.candidate;
    const auto profile_sha = c.condition.source.profile_file_sha256;
    const auto mark_name = *RecalibrationMarkFileName(profile_sha);
    const std::string mark_relative = std::string(kRecalibrationMarkFolderName) + "/" + mark_name;
    const auto make = [&](ConfirmSink& sink) { sink.settings = settings; sink.profile_name = c.profile_name; };
    const auto run = [&](const RecalibrationJobOutcome& outcome, const RecalibrationConfirmOptions& options, RecalibrationMarkWrite mark, ConfirmSink& sink) {
        return RunRecalibrationConfirmCore(outcome, kHash, options, mark, sink);
    };
    const auto fresh = [&](const std::string& name, const fs::path& from) { const auto copy = root / name; CopyFolder(from, copy); return copy; };

    {   // A check that fails asks for nothing: no read and no write.
        ConfirmSink sink;
        make(sink);
        CHECK(run(o, {}, RecalibrationMarkWrite::keep, sink).reason == "not-acknowledged" && sink.calls.empty());
        CHECK(run(o, RecalibrationConfirmOptions{false}, RecalibrationMarkWrite::skip, sink).reason == "not-acknowledged" && sink.calls.empty());
        CHECK(run(RecalibrationJobOutcome{}, {true}, RecalibrationMarkWrite::keep, sink).reason == "not-usable" && sink.calls.empty());
        auto unusable = o;
        unusable.verdict = RecalibrationVerdict::unusable; unusable.ready = false;
        CHECK(run(unusable, {true}, RecalibrationMarkWrite::keep, sink).reason == "not-usable" && sink.calls.empty());
        auto no_candidate = o;
        no_candidate.candidate.reset();
        CHECK(run(no_candidate, {true}, RecalibrationMarkWrite::keep, sink).reason == "not-usable" && sink.calls.empty());
        auto other_parent = o;
        other_parent.parent_sha256 = std::string(64, 'f');
        CHECK(run(other_parent, {true}, RecalibrationMarkWrite::keep, sink).reason == "not-usable" && sink.calls.empty());
        bool threw = false;
        try { (void)RunRecalibrationConfirmCore(o, nullptr, {true}, RecalibrationMarkWrite::keep, sink); } catch (const std::invalid_argument&) { threw = true; }
        CHECK(threw && sink.calls.empty() && Snapshot(settings) == before);
    }
    {   // The revision in force is read once, and nothing is written when it is not the candidate's parent or cannot be read.
        const auto moved = fresh("confirm-moved", settings);
        m2e::LayerTwoStrainDesignV3 layer{64.0, 0.5};
        FixedConditionV3Request tool;
        tool.settings_folder = moved; tool.kind = m2e::FixedCompositeRevisionKind::manual_adjustment; tool.layer_two = layer;
        tool.entered = m2e::FixedCompositeRevisionChangeV3::Entered{0.5, 0.0, 0.0};
        CHECK(MakeFixedCompositeConditionV3File(tool, kHash, kNow).made);
        ConfirmSink sink;
        make(sink);
        sink.settings = moved;
        const auto r = run(o, {true}, RecalibrationMarkWrite::keep, sink);
        CHECK(!r.written && r.reason == "condition-changed" && Has(r.message, "撮り直してください") && sink.calls == Calls{"read"});
        ConfirmSink unreadable;
        make(unreadable);
        unreadable.throw_read = true;
        CHECK(run(o, {true}, RecalibrationMarkWrite::keep, unreadable).reason == "condition-changed" && unreadable.calls == Calls{"read"});
    }
    {   // What is written is what was checked: an outcome whose bytes were altered asks for no write.
        ConfirmSink sink;
        make(sink);
        auto altered = o;
        altered.candidate->profile_bytes += " ";
        CHECK(run(altered, {true}, RecalibrationMarkWrite::keep, sink).reason == "write-failed" && sink.calls == Calls{"read"});
        sink.calls.clear();
        auto text = o;
        text.candidate->text += " ";
        CHECK(run(text, {true}, RecalibrationMarkWrite::keep, sink).reason == "write-failed" && sink.calls == Calls{"read"});
    }
    {   // The whole path, with the mark: the order, and the bytes that each write is given.
        ConfirmSink sink;
        make(sink);
        const auto r = run(o, {true}, RecalibrationMarkWrite::keep, sink);
        CHECK(r.written && r.reason.empty() && r.unverified && r.sequence == 2 && r.revision_sha256 == c.sha256);
        CHECK(sink.calls == (Calls{"read", "mark", "profile", "revision", "read", "record"}));
        CHECK(sink.mark_name == mark_name && Text(sink.mark_bytes) == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked));
        CHECK(sink.profile_bytes == c.profile_bytes && sink.revision && m2e::FormatFixedCompositeConditionV3(*sink.revision) + "\n" == c.text);
        const auto record = ParseRecalibrationConfirmation(Text(sink.record_bytes));
        CHECK(record && record->revision_sha256 == c.sha256 && record->unverified && record->kind == RecalibrationUnverifiedKind::unchecked && PlainRecord(Text(sink.record_bytes)));
        CHECK(Has(r.message, "未確認の校正として更新しました（改訂 2）") && HasLine(r.log_lines, "recalibration_confirmed=1 sequence=2 unverified=1 acknowledged=1 revision_sha256=" + c.sha256));
        CHECK(Snapshot(settings) == before);   // the sink wrote nothing real
        // The mark is named by the profile and holds nothing else.
        CHECK(Text(sink.mark_bytes).find(c.sha256) == std::string::npos && Text(sink.mark_bytes).find(profile_sha) != std::string::npos);
    }
    {   // With no mark the order is the window's of today.
        ConfirmSink sink;
        make(sink);
        const auto r = run(o, {true}, RecalibrationMarkWrite::skip, sink);
        CHECK(r.written && sink.calls == (Calls{"read", "profile", "revision", "read", "record"}) && sink.mark_name.empty() && sink.mark_bytes.empty());
    }
    {   // The kind of the mark follows the kind of the unchecked calibration; a checked calibration needs no acknowledgement and has a mark too.
        auto line = o;
        line.findings = {RecalibrationFinding{FindingClass::unverified, kGateLineNotMetCode, ""}};
        ConfirmSink a;
        make(a);
        const auto lr = run(line, {true}, RecalibrationMarkWrite::keep, a);
        CHECK(lr.written && Has(lr.message, "細かいずれの線に届いていない校正として更新しました") && Text(a.mark_bytes) == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::line_not_met));
        auto checked = o;
        checked.verdict = RecalibrationVerdict::usable; checked.findings.clear();
        ConfirmSink b;
        make(b);
        const auto cr_ = run(checked, {}, RecalibrationMarkWrite::keep, b);
        CHECK(cr_.written && !cr_.unverified && Text(b.mark_bytes) == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::none) && !Has(cr_.message, "未確認"));
        const auto record = ParseRecalibrationConfirmation(Text(b.record_bytes));
        CHECK(record && !record->unverified);
    }
    {   // A write that fails stops what follows. The mark is first: when it cannot be placed, no profile copy and no revision is asked for.
        ConfirmSink m;
        make(m);
        m.refuse_mark = true;
        CHECK(run(o, {true}, RecalibrationMarkWrite::keep, m).reason == "write-failed" && m.calls == (Calls{"read", "mark"}) && !m.revision && m.profile_bytes.empty());
        ConfirmSink p;
        make(p);
        p.refuse_profile = true;
        CHECK(run(o, {true}, RecalibrationMarkWrite::keep, p).reason == "write-failed" && p.calls == (Calls{"read", "mark", "profile"}) && !p.revision);
        ConfirmSink n;
        make(n);
        n.wrong_profile_name = "wpd-fixed-composite-profile-0000000000000000.json";
        CHECK(run(o, {true}, RecalibrationMarkWrite::keep, n).reason == "write-failed" && n.calls == (Calls{"read", "mark", "profile"}) && !n.revision);
        ConfirmSink v;
        make(v);
        v.refuse_revision = true;
        const auto vr = run(o, {true}, RecalibrationMarkWrite::keep, v);
        CHECK(!vr.written && vr.reason == "write-failed" && Has(vr.message, "前の校正のまま") && v.calls == (Calls{"read", "mark", "profile", "revision"}) && v.record_bytes.empty());
        ConfirmSink back;
        make(back);
        back.other_after = true;
        const auto br = run(o, {true}, RecalibrationMarkWrite::keep, back);
        CHECK(!br.written && br.reason == "readback-failed" && back.calls == (Calls{"read", "mark", "profile", "revision", "read"}) && back.record_bytes.empty());
        for (const auto* sink : {&m, &p, &n, &v, &back}) CHECK(sink->record_bytes.empty());
    }
    {   // The record of the confirmation does not undo it: a failure is in the log, and a sink with no place for it is not an error.
        ConfirmSink t;
        make(t);
        t.throw_record = true;
        const auto tr = run(o, {true}, RecalibrationMarkWrite::keep, t);
        CHECK(tr.written && HasLine(tr.log_lines, "recalibration_confirmation_record_written=0"));
        ConfirmSink q;
        make(q);
        q.no_record_place = true;
        const auto qr = run(o, {true}, RecalibrationMarkWrite::keep, q);
        CHECK(qr.written && !HasLine(qr.log_lines, "recalibration_confirmation_record_written=0") && q.record_bytes.empty());
    }

    // ---- The same bytes as the window's confirmation (the folder sink), and the mark as the only difference ----
    const auto staging = [&](const std::string& name) { return NewFolder(name); };
    const auto with_staging = [&](const fs::path& folder) { auto copy = o; copy.staging_folder = folder; return copy; };
    const auto window_settings = fresh("confirm-window", settings);
    const auto window_staging = staging("confirm-record-window");
    const auto window = ConfirmRecalibration(with_staging(window_staging), window_settings, kHash, {true});
    const auto skip_settings = fresh("confirm-skip", settings);
    const auto skip_staging = staging("confirm-record-skip");
    RecalibrationFolderConfirmSink skip_sink(skip_settings, skip_staging, kHash);
    const auto skip = RunRecalibrationConfirmCore(with_staging(skip_staging), kHash, {true}, RecalibrationMarkWrite::skip, skip_sink);
    CHECK(window.written && skip.written && window.reason == skip.reason && window.message == skip.message && window.log_lines == skip.log_lines);
    CHECK(window.revision_sha256 == skip.revision_sha256 && window.sequence == skip.sequence && window.unverified == skip.unverified);
    const auto window_all = Snapshot(window_settings);
    CHECK(window_all.count(mark_relative) == 1 && window_all.at(mark_relative) == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked));   // the window keeps the mark
    auto window_files = window_all;
    window_files.erase(mark_relative);   // what the window wrote before it kept the mark
    CHECK(window_files == Snapshot(skip_settings) && window_files.size() == before.size() + 2);   // a profile copy and a revision, as ever
    CHECK(!ReadAll(window_staging / "confirmation.json").empty() && ReadAll(window_staging / "confirmation.json") == ReadAll(skip_staging / "confirmation.json"));
    {   // A confirmation with no record folder keeps no record and says nothing about it.
        const auto bare = fresh("confirm-bare", settings);
        const auto result = ConfirmRecalibration(with_staging(fs::path{}), bare, kHash, {true});
        CHECK(result.written && !HasLine(result.log_lines, "recalibration_confirmation_record_written=0") && Snapshot(bare) == window_all);
    }
    const auto keep_settings = fresh("confirm-keep", settings);
    const auto keep_staging = staging("confirm-record-keep");
    RecalibrationFolderConfirmSink keep_sink(keep_settings, keep_staging, kHash);
    const auto kept = RunRecalibrationConfirmCore(with_staging(keep_staging), kHash, {true}, RecalibrationMarkWrite::keep, keep_sink);
    CHECK(kept.written && kept.message == window.message && kept.log_lines == window.log_lines);
    {
        auto kept_files = Snapshot(keep_settings);
        CHECK(kept_files.count(mark_relative) == 1 && kept_files[mark_relative] == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked));
        kept_files.erase(mark_relative);
        CHECK(kept_files == window_files);   // the mark is the only file that is more
        CHECK(ReadAll(keep_staging / "confirmation.json") == ReadAll(window_staging / "confirmation.json"));
        // The same outcome a second time stops at the first check and leaves everything, the mark too.
        const auto again_before = Snapshot(keep_settings);
        const auto again = RunRecalibrationConfirmCore(with_staging(keep_staging), kHash, {true}, RecalibrationMarkWrite::keep, keep_sink);
        CHECK(!again.written && again.reason == "condition-changed" && Snapshot(keep_settings) == again_before);
    }
    {   // A mark that is there with other bytes is not replaced and stops the confirmation before anything else is written; one with the same
        // bytes is done; a folder under the name of the mark is refused.
        const auto other = fresh("confirm-mark-other", settings);
        fs::create_directories(other / std::string(kRecalibrationMarkFolderName));
        { std::ofstream(other / std::string(kRecalibrationMarkFolderName) / mark_name, std::ios::binary) << "other bytes"; }
        const auto other_before = Snapshot(other);
        RecalibrationFolderConfirmSink sink(other, staging("confirm-record-other"), kHash);
        const auto r = RunRecalibrationConfirmCore(o, kHash, {true}, RecalibrationMarkWrite::keep, sink);
        CHECK(!r.written && r.reason == "write-failed" && Snapshot(other) == other_before && Active(other)->condition.revision.sequence == 1);

        const auto same = fresh("confirm-mark-same", settings);
        fs::create_directories(same / std::string(kRecalibrationMarkFolderName));
        { std::ofstream(same / std::string(kRecalibrationMarkFolderName) / mark_name, std::ios::binary) << FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked); }
        RecalibrationFolderConfirmSink same_sink(same, staging("confirm-record-same"), kHash);
        const auto sr = RunRecalibrationConfirmCore(o, kHash, {true}, RecalibrationMarkWrite::keep, same_sink);
        auto same_files = Snapshot(same);
        CHECK(sr.written && same_files[mark_relative] == FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked) && same_files.size() == window_files.size() + 1);

        const auto folder = fresh("confirm-mark-folder", settings);
        fs::create_directories(folder / std::string(kRecalibrationMarkFolderName) / mark_name);
        const auto folder_before = Snapshot(folder);
        RecalibrationFolderConfirmSink folder_sink(folder, staging("confirm-record-folder"), kHash);
        const auto fr = RunRecalibrationConfirmCore(o, kHash, {true}, RecalibrationMarkWrite::keep, folder_sink);
        CHECK(!fr.written && fr.reason == "write-failed" && Snapshot(folder) == folder_before && Active(folder)->condition.revision.sequence == 1);
    }

    // ---- The reader, over folders ----
    {
        const auto absent = ReadRecalibrationMarkFromFolders(root / "no-such-settings", {}, kHash);
        CHECK(absent == RecalibrationMarkState::not_calibrated);
        CHECK(ReadRecalibrationMarkFromFolders(settings, {}, kHash) == RecalibrationMarkState::not_calibrated);   // r000001 of a technician
        CHECK(ReadRecalibrationMarkFromFolders(skip_settings, {}, kHash) == RecalibrationMarkState::unknown);   // recalibrated with no mark (the window before it kept one)
        CHECK(ReadRecalibrationMarkFromFolders(window_settings, {}, kHash) == RecalibrationMarkState::unchecked);   // recalibrated by the window, which keeps the mark
        CHECK(ReadRecalibrationMarkFromFolders(keep_settings, {}, kHash) == RecalibrationMarkState::unchecked);
        // The other two kinds, made by the confirmation itself.
        auto line = o;
        line.findings = {RecalibrationFinding{FindingClass::unverified, kGateLineNotMetCode, ""}};
        const auto line_settings = fresh("confirm-line", settings);
        RecalibrationFolderConfirmSink line_sink(line_settings, staging("confirm-record-line"), kHash);
        CHECK(RunRecalibrationConfirmCore(line, kHash, {true}, RecalibrationMarkWrite::keep, line_sink).written);
        CHECK(ReadRecalibrationMarkFromFolders(line_settings, {}, kHash) == RecalibrationMarkState::line_not_met);
        auto checked = o;
        checked.verdict = RecalibrationVerdict::usable; checked.findings.clear();
        const auto checked_settings = fresh("confirm-checked", settings);
        RecalibrationFolderConfirmSink checked_sink(checked_settings, staging("confirm-record-checked"), kHash);
        CHECK(RunRecalibrationConfirmCore(checked, kHash, {}, RecalibrationMarkWrite::keep, checked_sink).written);
        CHECK(ReadRecalibrationMarkFromFolders(checked_settings, {}, kHash) == RecalibrationMarkState::checked);
        // The reader reads and makes nothing.
        const auto read_before = Snapshot(keep_settings);
        const auto read_listing = Listing(keep_settings);
        (void)ReadRecalibrationMarkFromFolders(keep_settings, root / "no-such-records", kHash);
        CHECK(Snapshot(keep_settings) == read_before && Listing(keep_settings) == read_listing);
    }
    {   // A revision on top that keeps the profile keeps the answer (the key is the profile).
        const auto top = fresh("confirm-top", keep_settings);
        m2e::LayerTwoStrainDesignV3 layer{64.0, 0.5};
        FixedConditionV3Request adjust;
        adjust.settings_folder = top; adjust.kind = m2e::FixedCompositeRevisionKind::manual_adjustment; adjust.layer_two = layer;
        adjust.entered = m2e::FixedCompositeRevisionChangeV3::Entered{0.5, 0.0, 0.0};
        CHECK(MakeFixedCompositeConditionV3File(adjust, kHash, kNow).made && Active(top)->condition.revision.sequence == 3);
        CHECK(ReadRecalibrationMarkFromFolders(top, {}, kHash) == RecalibrationMarkState::unchecked);
        FixedConditionV3Request within;
        within.settings_folder = top; within.kind = m2e::FixedCompositeRevisionKind::rollback; within.restore_sequence = 2; within.layer_two = layer;
        CHECK(MakeFixedCompositeConditionV3File(within, kHash, kNow).made && Active(top)->condition.revision.sequence == 4);
        CHECK(ReadRecalibrationMarkFromFolders(top, {}, kHash) == RecalibrationMarkState::unchecked);
    }
    {   // A confirmation that stopped half way (the mark and the profile copy are there, the revision is not): the answer is the earlier one.
        const auto half = fresh("confirm-half", settings);
        fs::create_directories(half / std::string(kRecalibrationMarkFolderName));
        { std::ofstream(half / std::string(kRecalibrationMarkFolderName) / mark_name, std::ios::binary) << FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked); }
        { std::ofstream(half / c.profile_name, std::ios::binary) << c.profile_bytes; }
        CHECK(Active(half)->condition.revision.sequence == 1 && ReadRecalibrationMarkFromFolders(half, {}, kHash) == RecalibrationMarkState::not_calibrated);
    }
    {   // A mark that is gone, empty, cut short, of another format or of another profile is unknown (the side of "unchecked"), and so is one that
        // cannot be a file. The mark of a prefix twin (the same 16 digits, another profile) is not taken.
        const auto marks = [&](const fs::path& folder) { return folder / std::string(kRecalibrationMarkFolderName); };
        const auto good = FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked);
        const auto put = [&](const std::string& name, const std::string& text) {
            const auto copy = fresh(name, keep_settings);
            fs::remove(marks(copy) / mark_name);
            { std::ofstream(marks(copy) / mark_name, std::ios::binary) << text; }   // an empty text makes an empty file
            return copy;
        };
        const auto twin = profile_sha.substr(0, 16) + std::string(48, profile_sha[16] == '0' ? '1' : '0');
        const auto bad = std::vector<std::pair<std::string, std::string>>{
            {"confirm-bad-empty", ""}, {"confirm-bad-cut", good.substr(0, good.size() / 2)}, {"confirm-bad-brace", "{"}, {"confirm-bad-twin", FormatRecalibrationMark(twin, RecalibrationUnverifiedKind::none)},
            {"confirm-bad-other", FormatRecalibrationMark(std::string(64, 'a'), RecalibrationUnverifiedKind::none)}, {"confirm-bad-version", [&] { auto t = good; t.replace(t.find("v1"), 2, "v2"); return t; }()},
            {"confirm-bad-kind", [&] { auto t = good; t.replace(t.find("unchecked"), 9, "mystery"); return t; }()}, {"confirm-bad-long", good + std::string(kMaximumRecalibrationMarkBytes, ' ')}};
        for (const auto& [name, text] : bad) {
            const auto copy = put(name, text);
            CHECK(ReadRecalibrationMarkFromFolders(copy, {}, kHash) == RecalibrationMarkState::unknown);
        }
        {   // Only the unfinished file is there, or the folder is there and the file is not.
            const auto copy = put("confirm-bad-partial", "");
            fs::remove(marks(copy) / mark_name);
            { std::ofstream(marks(copy) / (mark_name + ".partial"), std::ios::binary) << good; }
            CHECK(ReadRecalibrationMarkFromFolders(copy, {}, kHash) == RecalibrationMarkState::unknown);
            fs::remove(marks(copy) / (mark_name + ".partial"));
            CHECK(ReadRecalibrationMarkFromFolders(copy, {}, kHash) == RecalibrationMarkState::unknown);
        }
        {   // A folder in the place of the file; no marks folder; a plain file in the place of the folder.
            const auto copy = fresh("confirm-bad-dir", keep_settings);
            fs::remove(marks(copy) / mark_name);   // the copy holds the mark as a file; the file goes and a folder takes its name
            fs::create_directories(marks(copy) / mark_name);
            CHECK(fs::is_directory(marks(copy) / mark_name));
            CHECK(ReadRecalibrationMarkFromFolders(copy, {}, kHash) == RecalibrationMarkState::unknown);
            const auto none = fresh("confirm-bad-no-folder", keep_settings);
            fs::remove_all(marks(none));
            CHECK(ReadRecalibrationMarkFromFolders(none, {}, kHash) == RecalibrationMarkState::unknown);
            const auto file = fresh("confirm-bad-file", keep_settings);
            fs::remove_all(marks(file));
            { std::ofstream(marks(file), std::ios::binary) << good; }
            CHECK(ReadRecalibrationMarkFromFolders(file, {}, kHash) == RecalibrationMarkState::unknown);
        }
    }
    {   // A calibration that was confirmed before the mark existed: no mark, and the window's earlier record names the revision.
        const auto earlier = NewFolder("confirm-earlier");
        const auto written = ReadAll(keep_staging / "confirmation.json");
        const auto put = [&](const std::string& run, const std::string& text) {
            fs::create_directories(earlier / run / "recalibration");
            std::ofstream(earlier / run / "recalibration" / "confirmation.json", std::ios::binary) << text;
        };
        const auto old_settings = fresh("confirm-old", skip_settings);   // recalibrated before the window kept the mark: no mark
        CHECK(ReadRecalibrationMarkFromFolders(old_settings, earlier, kHash) == RecalibrationMarkState::unknown);   // no record yet
        put("run-0001", written);
        CHECK(Has(written, "\"unverified\":true") && ReadRecalibrationMarkFromFolders(old_settings, earlier, kHash) == RecalibrationMarkState::unchecked);
        CHECK(ReadRecalibrationMarkFromFolders(old_settings, {}, kHash) == RecalibrationMarkState::unknown);   // no folder of records given
        {
            auto text = written;
            text.replace(text.find("\"unverified\":true"), 17, "\"unverified\":false");
            const auto checked = NewFolder("confirm-earlier-checked");
            fs::create_directories(checked / "run-0001" / "recalibration");
            { std::ofstream(checked / "run-0001" / "recalibration" / "confirmation.json", std::ios::binary) << text; }
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, checked, kHash) == RecalibrationMarkState::checked);
        }
        {   // A record of another revision, one over 4 KiB and a plain file in the place of a folder are not taken.
            const auto others = NewFolder("confirm-earlier-others");
            auto other = written;
            other.replace(other.find(c.sha256), c.sha256.size(), std::string(64, 'e'));
            fs::create_directories(others / "run-0001" / "recalibration");
            { std::ofstream(others / "run-0001" / "recalibration" / "confirmation.json", std::ios::binary) << other; }
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, others, kHash) == RecalibrationMarkState::unknown);
            const auto large = NewFolder("confirm-earlier-large");
            fs::create_directories(large / "run-0001" / "recalibration");
            { std::ofstream(large / "run-0001" / "recalibration" / "confirmation.json", std::ios::binary) << written << std::string(4096, ' '); }
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, large, kHash) == RecalibrationMarkState::unknown);
            const auto plain = NewFolder("confirm-earlier-plain");
            fs::create_directories(plain / "run-0001");
            { std::ofstream(plain / "run-0001" / "recalibration", std::ios::binary) << written; }
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, plain, kHash) == RecalibrationMarkState::unknown);
        }
        {   // Only the newest 200 runs are looked at: 200 newer runs push this one out.
            const auto many = NewFolder("confirm-earlier-many");
            fs::create_directories(many / "a-run" / "recalibration");
            { std::ofstream(many / "a-run" / "recalibration" / "confirmation.json", std::ios::binary) << written; }
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, many, kHash) == RecalibrationMarkState::unchecked);
            for (int i = 0; i < 200; ++i) fs::create_directories(many / ("z-run-" + std::to_string(1000 + i)));
            CHECK(ReadRecalibrationMarkFromFolders(old_settings, many, kHash) == RecalibrationMarkState::unknown);
        }
        // A mark that is there wins over the earlier record, and the earlier record is not looked at for a calibration that is not ours.
        CHECK(ReadRecalibrationMarkFromFolders(keep_settings, earlier, kHash) == RecalibrationMarkState::unchecked);
        CHECK(ReadRecalibrationMarkFromFolders(settings, earlier, kHash) == RecalibrationMarkState::not_calibrated);
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc < 4) throw std::invalid_argument("usage: a0_recalibration_job_tests <rig-profile-v2 fixture folder> <StillReview exe> <on|off> [full|core|confirm]");
        ps::detail::Hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        fixture = ReadAll(fs::path(argv[1]) / "calibrated-draft.json");
        if (fixture.empty()) throw std::invalid_argument("the fixture is missing");
        fs::path parent = fs::temp_directory_path();
        {
            char* value = nullptr;
            std::size_t length = 0;
            if (_dupenv_s(&value, &length, "A0_TEST_TMPDIR") == 0 && value != nullptr) {
                if (*value != 0) parent = fs::path(value);
                std::free(value);
            }
        }
        root = parent / ("recalibration-job-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
        fs::create_directories(root);
        const auto started = std::chrono::steady_clock::now();
        const auto lap = [&](const char* name) { std::cerr << name << " done at " << Since(started) << " s\n"; };
        if (argc >= 5 && std::string(argv[4]) == "core") {   // the job core with a sink of its own (its own test of ctest)
            const auto core_pair = MakePair("pair");
            lap("frames");
            JobCore(core_pair); lap("the job core");
            std::error_code ignored_core;
            fs::remove_all(root, ignored_core);
            std::cout << "recalibration job (the core with a sink of its own): " << checks << " checks, " << failures << " failures\n";
            return failures == 0 ? 0 : 1;
        }
        if (argc >= 5 && std::string(argv[4]) == "confirm") {   // the confirmation core and the mark with sinks of their own (their own test of ctest)
            MarkFormat(); lap("the mark's format");
            MarkDecisions(); lap("the reader's decisions");
            const auto confirm_pair = MakePair("pair");
            lap("frames");
            ConfirmCore(confirm_pair); lap("the confirmation core");
            std::error_code ignored_confirm;
            fs::remove_all(root, ignored_confirm);
            std::cout << "recalibration job (the confirmation core and the mark): " << checks << " checks, " << failures << " failures\n";
            return failures == 0 ? 0 : 1;
        }
        PlainRecordSelfTest(); lap("check of a record's text");
        Decisions(); lap("decisions");
        if (argc >= 5 && std::string(argv[4]) == "decisions") {   // the decisions alone (not run by ctest)
            std::error_code ignored_decisions;
            fs::remove_all(root, ignored_decisions);
            std::cout << "recalibration job (decisions only): " << checks << " checks, " << failures << " failures\n";
            return failures == 0 ? 0 : 1;
        }
        const auto pair = MakePair("pair");
        lap("frames");
        if (argc >= 5 && std::string(argv[4]) == "mat-whole") {   // the mat path through the job on rendered pictures (not run by ctest)
            MatWholeJob(); lap("the mat path through the job");
            std::error_code ignored_whole;
            fs::remove_all(root, ignored_whole);
            std::cout << "recalibration job (the mat path through the job): " << checks << " checks, " << failures << " failures\n";
            return failures == 0 ? 0 : 1;
        }
        if (argc >= 5 && std::string(argv[4]) == "mat-pair") {   // the pair on the mat alone and the command line (not run by ctest)
            MatPairFirst(pair); lap("the pair on the mat alone");
            CommandLine(pair, argv[2], std::string(argv[3]) == "on"); lap("command line");
            std::error_code ignored_mat;
            fs::remove_all(root, ignored_mat);
            std::cout << "recalibration job (the pair on the mat alone): " << checks << " checks, " << failures << " failures\n";
            return failures == 0 ? 0 : 1;
        }
        JobRefusals(pair); lap("refusals");
        SeparateReasons(pair); lap("separate reasons");
        StopAfterTheComputation(pair); lap("stop after the computation");
        RefusedBeforeThePlan(pair); lap("refused before the plan");
        MatPairFirst(pair); lap("the pair on the mat alone");
        OutsideEnvelope(pair); lap("outside the envelope");
        WholeJob(pair); lap("whole job and confirmation");
        RefusePolicy(pair); lap("refuse policy");
        UncheckedProfile(pair); lap("unchecked profile");
        LineNotMetConfirmation(pair); lap("line not met, confirmation");
        BeyondEnvelopeInTheReport(pair); lap("the sample's registration beyond the ranges, in the report");
        VerificationDiagnosticsInTheReport(pair); lap("the check's diagnostics, in the report");
        CommandLine(pair, argv[2], std::string(argv[3]) == "on"); lap("command line");
        if (argc >= 5 && std::string(argv[4]) == "full") { BothMoved(20.0, 50.0); lap("both moved"); MatWholeJob(); lap("the mat path through the job"); }
        std::error_code ignored;
        fs::remove_all(root, ignored);
    } catch (const std::exception& e) {
        std::cerr << "FAILED: an exception: " << e.what() << '\n';
        return 1;
    }
    std::cout << "recalibration job: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
