#include "a0/phase0/experimental/agent_stage2_condition.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/wpd_agent_product_still.hpp"
#include "record_root_test_seam.hpp"
#include "wpd_still_fake.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace records = a0::phase0::record_store;
namespace m2 = a0::m2::experimental;
namespace synthetic = a0::phase0::experimental::pair_synthetic;
using namespace a0::phase0::experimental;

struct FactoryStage {
    enum class StillCloseProgress { waiting, closed, failed };
    struct View {
        std::array<std::wstring, 2> ids;
        AgentCondition condition;
        std::shared_ptr<const FixedPreviewPlan> drawn;
        std::optional<LivePlacementGrant> grant;
        std::shared_ptr<LiveRegistrationRuntime> runtime;
        unsigned unentered_presses{};
    };
    bool CanFreezeStillView() { return false; }
    bool BeginStillClose() { return false; }
    StillCloseProgress PollStillClose() { return StillCloseProgress::failed; }
    std::optional<View> FreezeStillView(std::uint32_t) { return std::nullopt; }
    bool ReturnToAutomatic(std::uint32_t) { return false; }
    void EndStillClose() {}
};

// Exercise the native factory's compile contract without taking a real lease,
// opening a native device, or requiring any body in this test process.
[[maybe_unused]] WpdAgentStage3Boundaries<FactoryStage> CompileNativeFactory(
    const records::TrustedRecordRoot& root, const a0::phase0::HardwareProcessLease& lease) {
    struct Registration {
        std::string map_sha256;
        std::array<std::string, 2> identities;
    };
    WpdAgentProductStillHost host{lease, WpdAgentStillClock::now(), [] { return false; },
        [](IPortableDevice*) { return std::string{}; }, [](std::string_view) {}};
    return MakeWpdAgentProductStillBoundaries<FactoryStage>(root, std::move(host),
        [] { return std::optional<Registration>{}; });
}

void Check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

class CaptureSandbox {
public:
    CaptureSandbox() : parent_(fs::temp_directory_path().lexically_normal()) {
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        const auto now = WpdAgentStillClock::now().time_since_epoch().count();
        path_ = parent_ / ("a0-v3-capture-" + std::to_string(now));
        Check(fs::create_directory(path_), "capture test folder is exclusive");
        records::test_seam::SetKnownFolderBase(path_ / "A0CameraStitcher");
        records::test_seam::SetDriveType(DRIVE_FIXED);
    }
    ~CaptureSandbox() {
        if (path_.parent_path() == parent_ && path_.filename().native().starts_with(L"a0-v3-capture-")) {
            std::error_code ignored;
            fs::remove_all(path_, ignored);
        }
    }
    [[nodiscard]] const fs::path& Path() const { return path_; }
private:
    fs::path parent_, path_;
};

void PreflightApprovalAndVerifiedCapture() {
    const CaptureSandbox sandbox;
    const auto root = records::TrustedRecordRoot::ForKnownFolder();
    (void)records::EnsureRootFolders(root);
    CameraHoldSession holds;
    const auto location = records::HoldsLocation::From(root);
    const std::vector<std::string> aliases{"CAM-A", "CAM-B"};
    const std::string digest(64, 'a');
    const auto initial = ReadCameraHolds(holds, location, aliases, digest);
    Check(initial.holds_readable && initial.holds.size() == 1, "new test root has its initial hold");
    const auto& hold = initial.holds.front();
    Check(ReleaseCameraHold(holds, location, aliases, digest, hold.hold_serial, false, true, hold.recovery) ==
        ReleaseCameraHoldResult::released, "synthetic operator acknowledges initial hold");
    const auto run = records::RunId::Check("run-100-1").value();
    WpdAgentStillCaptureRequest request{run, {"CAM-A", "CAM-B"}, digest,
        WpdAgentStillClock::now() + std::chrono::seconds{10}, {}};
    WpdAgentStillCaptureControl control;
    std::array<Fake, 2> body;
    std::array<unsigned, 2> closed{};
    std::array<bool, 2> opened{};
    bool approved = false;
    for (auto& camera : body) {
        camera.capture_setting = [](DWORD code) -> std::vector<unsigned char> {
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
    }
    WpdAgentStillCaptureBoundaries io;
    io.current_registration_digest = [&] { return digest; };
    io.settings_write_hold = [] { return false; };
    io.open = [&](std::string_view alias, ProductCaptureSession phase) {
        Check(approved || phase == ProductCaptureSession::Preflight, "unapproved settings never open an exposure session");
        Check(alias == "CAM-A" || alias == "CAM-B", "camera opening uses a registered alias");
        const std::size_t index = alias == "CAM-A" ? 0 : 1;
        Check(!opened[index], "each camera has only one active session");
        opened[index] = true;
        return WpdAgentStillPort{
            [&, index](auto* command) {
                auto reply = body[index].Emulate(command);
                DWORD command_id{};
                if (body[index].current_operation == 0x1009 && reply.results &&
                    command->GetUnsignedIntegerValue(WPD_PROPERTY_COMMON_COMMAND_ID, &command_id) == S_OK &&
                    command_id == WPD_COMMAND_MTP_EXT_EXECUTE_COMMAND_WITH_DATA_TO_READ.pid) {
                    // The shared fake uses three-byte chunks for small protocol tests.
                    Check(reply.results->SetUnsignedIntegerValue(WPD_PROPERTY_MTP_EXT_OPTIMAL_TRANSFER_BUFFER_SIZE, 64 * 1024) == S_OK,
                        "synthetic object returns a practical transfer chunk size");
                }
                return reply;
            },
            [&, index] { return opened[index]; },
            [&, index] { opened[index] = false; ++closed[index]; return true; }};
    };
    const auto result = RunWpdAgentStillCapture(request, io, root, holds, control);
    Check(result.settings && result.settings->bodies[0] == result.settings->bodies[1] &&
        result.settings->bodies[0][3] == std::vector<unsigned char>{1}, "both WPD preflights returned genuine setting bytes");
    Check(closed == std::array<unsigned, 2>{1, 1} && body[0].shutters == 0 && body[1].shutters == 0 &&
        result.result.camera_side == WpdAgentV3CameraSide::NotSent && !result.may_restart,
        "unapproved settings close both cameras and send no shutter");
    Check(ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "fully observed nonshooting preflight clears its marks");

    const auto approval = WpdAgentCaptureApprovalRecord(digest, result.settings->bodies[0]);
    records::WriteApprovedSettingsExclusive(root, std::vector<unsigned char>(approval.begin(), approval.end()),
        WpdAgentStillClock::now() + std::chrono::seconds{5});
    approved = true;

    const auto fixture = fs::path(__FILE__).parent_path() / "fixtures" / "rig-profile-v2" / "calibrated-draft.json";
    const auto profile = synthetic::ReadText(fixture);
    Check(!profile.empty(), "the synthetic rig profile fixture is available");
    const auto mount = m2::MountOrientation::normal;
    const auto settings = synthetic::MakeSettings(sandbox.Path() / "settings", synthetic::ProfileText(profile, false),
        mount, synthetic::TallRaster());
    const auto condition = ReadAgentCondition(settings.folder);
    Check(condition.Read(), "the product condition reader loaded the generated revision");
    const auto drawn = PlanFixedPreviewV3(*condition.source.loaded_v3, mount, 400, 267);
    Check(!drawn.skip && drawn.live, "the product can draw the synthetic registered preview");
    LiveRegistrationRuntime::Config runtime_config;
    runtime_config.base_pose = condition.source.loaded_v3->condition.base_pose;
    runtime_config.condition_sha256 = condition.sha256;
    LiveRegistrationRuntime runtime(std::move(runtime_config), condition.source.loaded_v3->profile.parameters);
    runtime.PublishBase(drawn);
    const auto displayed_plan = runtime.BasePlan();
    const auto frozen = runtime.BeginCapture(displayed_plan);
    Check(frozen.grant.has_value(), "the registered preview supplied a frozen placement");
    const auto setup = wpd_agent_product_still_detail::CaptureSetupFromFrozenView(condition, displayed_plan.get(), frozen.grant);
    Check(setup.geometry.width == 400 && setup.geometry.height == 267 && setup.geometry.overlap == 120 &&
        setup.geometry.vertical == 0 && setup.geometry.revision == frozen.grant->serial && setup.geometry.orientation == mount,
        "the product setup took review geometry from the frozen preview");
    std::vector<std::size_t> shutter_order;
    shutter_order.reserve(body.size());
    for (std::size_t i = 0; i < body.size(); ++i) {
        const auto input = sandbox.Path() / (aliases[i] + ".jpg");
        synthetic::WriteJpeg(input, synthetic::Flat(i == 0 ? 128 : 129));
        body[i].jpeg = synthetic::ReadBytes(input);
        Check(!body[i].jpeg.empty(), "synthetic original was encoded");
        body[i].on_shutter = [&, i] { shutter_order.push_back(i); };
    }
    Check(body[0].jpeg != body[1].jpeg, "the two synthetic originals can be distinguished");

    const auto capture_id = records::RunId::Check("run-100-2").value();
    WpdAgentStillCaptureRequest capture{capture_id, {"CAM-A", "CAM-B"}, digest,
        WpdAgentStillClock::now() + std::chrono::seconds{180}, setup};
    WpdAgentStillCaptureControl capture_control;
    unsigned verified_reviews = 0;
    io.verified_review = [&](const m2::SavedFixedCompositeRegistration&) { ++verified_reviews; };
    const auto completed = RunWpdAgentStillCapture(capture, io, root, holds, capture_control);
    Check(shutter_order == std::vector<std::size_t>{0, 1} && body[0].shutters == 1 && body[1].shutters == 1,
        "approved capture sent one shutter to each camera in A/B order");
    Check(body[0].object_reads == 1 && body[1].object_reads == 1 && closed == std::array<unsigned, 2>{3, 3} &&
        !opened[0] && !opened[1], "both originals were downloaded once and all preflight and capture sessions closed");
    Check(completed.result.camera_side == WpdAgentV3CameraSide::Complete && completed.may_restart &&
        ReadCameraHolds(holds, location, aliases, digest).holds.empty(), "verified capture cleared both prospective holds");
    Check(completed.result.kind == WpdAgentV3ResultKind::Composite && completed.result.images.size() == 3 &&
        verified_reviews == 1 && completed.result.choices == std::vector{WpdAgentV3Choice::Retake, WpdAgentV3Choice::Output},
        "capture produced a verified composite and offered it for output");

    const auto folder = root.Path() / "pairs" / capture_id.Str();
    const auto receipt = m2::LoadSavedStillReview(folder / "review" / "uncalibrated-review.json");
    Check(receipt.pair_id == capture_id.Str() && receipt.fixed_composite_registration &&
        receipt.fixed_composite_registration->condition_sha256 == settings.loaded.file_sha256 &&
        receipt.report_sha256 == synthetic::Sha(receipt.report), "the saved report verifies the pair, condition and report bytes");
    Check(receipt.geometry.width == setup.geometry.width && receipt.geometry.height == setup.geometry.height &&
        receipt.geometry.overlap == setup.geometry.overlap && receipt.geometry.revision == frozen.grant->serial,
        "the verified report kept the product's frozen preview metadata");
    const std::array original_paths{receipt.camera_a_original, receipt.camera_b_original};
    const std::array original_hashes{receipt.camera_a_sha256, receipt.camera_b_sha256};
    const std::array original_sizes{receipt.camera_a_bytes, receipt.camera_b_bytes};
    for (std::size_t i = 0; i < body.size(); ++i) {
        const auto original = folder / "capture" / aliases[i] / "original.jpg";
        const auto& image = completed.result.images[i];
        Check(original_paths[i] == original && synthetic::ReadBytes(original) == body[i].jpeg &&
            original_sizes[i] == body[i].jpeg.size() && original_hashes[i] == synthetic::Sha(original) &&
            image.role == WpdAgentV3ImageRole::Original && image.camera_alias == aliases[i] &&
            image.bytes == original_sizes[i] && image.sha256 == original_hashes[i], "original file, receipt and image identity agree");
    }
    const auto& composite = completed.result.images.back();
    Check(receipt.jpeg == folder / "review" / "uncalibrated-review.jpg" && receipt.jpeg_bytes > 0 &&
        receipt.jpeg_bytes == fs::file_size(receipt.jpeg) && receipt.jpeg_sha256 == synthetic::Sha(receipt.jpeg) &&
        composite.role == WpdAgentV3ImageRole::Composite && !composite.camera_alias &&
        composite.bytes == receipt.jpeg_bytes && composite.sha256 == receipt.jpeg_sha256,
        "composite file, receipt and image identity agree");
}

void ProjectVerifiedComposite() {
    m2::SavedStillReview saved;
    saved.jpeg_sha256 = std::string(64, 'd');
    saved.jpeg_bytes = 141;
    saved.fixed_composite_registration.emplace();
    auto& record = *saved.fixed_composite_registration;
    record.registration.photo_correction.emplace();
    record.registration.photo_correction->outcome = "kept-by-hand";
    record.limits.seam_limit_px = 3.1;
    record.registration.gate.after.maximum_px = 4.2;
    record.registration.warning_tolerance = m2::WarningToleranceRecord{3.1, "seam-line"};
    record.seam_column = 200;
    WpdAgentV3Result result;
    result.run_id = "run-100-2";
    result.choices = {WpdAgentV3Choice::Retake};
    result.camera_side = WpdAgentV3CameraSide::Deadline;
    result.record.past_deadline = true;
    wpd_agent_still_capture_detail::AddComposite(result, saved);
    Check(result.choices == std::vector{WpdAgentV3Choice::Retake, WpdAgentV3Choice::Output} &&
        result.kind == WpdAgentV3ResultKind::Composite && result.record.over_line &&
        result.record.photo_correction == WpdAgentV3PhotoCorrection::KeptByHand &&
        result.warnings.size() == 2 && result.images.front().sha256 == saved.jpeg_sha256 &&
        result.seam_column == 200U, "verified composite remains available with over-line and deadline warnings");
}

// ---- Every warning of the registration record reaches the capture result ----

// The seam gate of a saved review: its largest displacement against the tolerance of the warnings (the line of the gate is 3.1).
enum class GateCase { under_tolerance, not_measured, over_tolerance };

void Require(bool value, std::string_view what, std::string_view detail) {
    if (!value) throw std::runtime_error(std::string(what) + ": " + std::string(detail));
}

m2::SavedStillReview SavedReview(GateCase gate, const std::vector<m2::WarningCode>& codes, const char* outcome = "kept-by-hand") {
    m2::SavedStillReview saved;
    saved.jpeg_sha256 = std::string(64, 'd');
    saved.jpeg_bytes = 141;
    saved.fixed_composite_registration.emplace();
    auto& record = *saved.fixed_composite_registration;
    record.registration.photo_correction.emplace();
    record.registration.photo_correction->outcome = outcome;
    record.limits.seam_limit_px = 3.1;
    record.registration.gate.after.maximum_px = gate == GateCase::not_measured ? std::optional<double>{} :
        gate == GateCase::under_tolerance ? std::optional<double>{0.5} : std::optional<double>{4.2};
    record.registration.warning_tolerance = m2::WarningToleranceRecord{gate == GateCase::under_tolerance ? 1.0 : 3.1, "seam-line"};
    record.seam_column = 200;
    for (const auto code : codes) {
        m2::RegistrationWarning warning;
        warning.code = code;
        record.warnings.push_back(warning);
    }
    return saved;
}

WpdAgentV3Result NewResult(bool past_deadline = false) {
    WpdAgentV3Result result;
    result.run_id = "run-100-2";
    result.choices = {WpdAgentV3Choice::Retake};
    if (past_deadline) {
        result.camera_side = WpdAgentV3CameraSide::Deadline;
        result.record.past_deadline = true;
    }
    return result;
}

// Whether the agreement's rules let a code into the warnings of a result with this gate (the rest are said in rows of the kind warningNote).
bool InWarnings(WpdAgentV3WarningCode code, GateCase gate) {
    switch (code) {
    case WpdAgentV3WarningCode::SeamDisplacement: return gate == GateCase::over_tolerance;
    case WpdAgentV3WarningCode::SeamUnmeasurable:
    case WpdAgentV3WarningCode::GateNotRun: return gate == GateCase::not_measured;
    default: return true;
    }
}

std::vector<std::string> RowTexts(const WpdAgentV3Result& result, std::string_view kind) {
    std::vector<std::string> texts;
    for (const auto& row : result.rows) {
        if (row.kind == kind) texts.push_back(row.text);
    }
    return texts;
}

// The sentence of the window for one warning of a record, as the pipe says it.
std::string PipeSentenceOf(const m2::SavedFixedCompositeRegistration& record, std::size_t index) {
    return wpd_agent_still_capture_detail::FitPipeText(
        RegistrationWarningLine(record.warnings.at(index), pair_review_detail::ContextOf(record)));
}

void CheckResultRules(const WpdAgentV3Result& result, std::string_view what) {
    const char* refusal = wpd_agent_v3_detail::CheckResult(result, {});
    Require(refusal == nullptr, what, refusal ? refusal : "");
}

void EveryWarningOfTheRecordReachesTheResult() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    // Every code of the record, from its own tables: a code added there with no code in the agreement fails here and in AddComposite.
    std::vector<m2::WarningCode> codes;
    for (std::size_t i = 0; !m2::WarningCodeText(static_cast<m2::WarningCode>(i)).empty(); ++i) {
        codes.push_back(static_cast<m2::WarningCode>(i));
    }
    Check(codes.size() == m2::kWarningCodeTexts.size() + m2::kWarningCodeTextsV9.size(), "the codes of the record are the codes of its tables");
    Check(kWpdAgentV3WarningCodeNames.size() == codes.size() + 1U && kWpdAgentV3MaxWarnings == codes.size() + 1U,
        "the agreement has every code of the record and the code of the deadline");
    for (const auto code : codes) {
        const auto name = m2::WarningCodeText(code);
        Require(capture_detail::PipeWarningCodeOf(code) == WpdAgentV3WarningCodeFromName(name).value(), "a code of the record has its own code in the agreement", name);
    }

    for (const auto gate : {GateCase::under_tolerance, GateCase::not_measured, GateCase::over_tolerance}) {
        // Each code alone: in the warnings with the sentence of the window, or in a warningNote row with the same sentence.
        for (const auto code : codes) {
            const auto name = m2::WarningCodeText(code);
            const auto saved = SavedReview(gate, {code});
            const auto& record = *saved.fixed_composite_registration;
            auto result = NewResult();
            capture_detail::AddComposite(result, saved);
            const auto sentence = PipeSentenceOf(record, 0);
            Require(sentence != capture_detail::kUnshowableText, "the sentence of the window passes the rules of the pipe", name);
            const auto pipe = capture_detail::PipeWarningCodeOf(code);
            const auto found = std::ranges::find(result.warnings, pipe, &WpdAgentV3Warning::code);
            const auto notes = RowTexts(result, "warningNote");
            if (InWarnings(pipe, gate)) {
                Require(found != result.warnings.end() && found->text == sentence && notes.empty(), "the warning is in the warnings with the sentence of the window", name);
            } else {
                Require(found == result.warnings.end() && notes == std::vector<std::string>{sentence}, "the warning is in a warningNote row with the sentence of the window", name);
            }
            Require(result.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "a warning of the record is never accepted without warnings", name);
            CheckResultRules(result, name);
        }

        // All of them in one record: none is dropped, and the result keeps the agreement's rules.
        const auto saved = SavedReview(gate, codes);
        auto result = NewResult();
        capture_detail::AddComposite(result, saved);
        const auto in_warnings = static_cast<std::size_t>(std::ranges::count_if(codes, [&](auto code) {
            return InWarnings(capture_detail::PipeWarningCodeOf(code), gate);
        }));
        Check(result.warnings.size() == in_warnings && RowTexts(result, "warningNote").size() == codes.size() - in_warnings,
            "every warning of the record is in the warnings or in a warningNote row");
        Check(result.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "all the warnings: accepted with warnings");
        CheckResultRules(result, "a result with every warning of the record");

        // ...and with the deadline of the capture besides, which is a code of the agreement only.
        auto late = NewResult(true);
        capture_detail::AddComposite(late, saved);
        Check(late.warnings.size() == in_warnings + 1U && late.warnings.size() <= kWpdAgentV3MaxWarnings &&
            std::ranges::any_of(late.warnings, [](const auto& warning) { return warning.code == WpdAgentV3WarningCode::CaptureDeadline; }),
            "the deadline is one more warning");
        CheckResultRules(late, "a late result with every warning of the record");

        // The rows: the status lines of the window, the tolerance, the notes. The result rows fit the limit.
        std::vector<std::string> status;
        for (auto& line : RegistrationStatusLines(*saved.fixed_composite_registration)) {
            auto fitted = capture_detail::FitPipeTextOrEmpty(std::move(line));
            if (!fitted.empty()) status.push_back(std::move(fitted));
        }
        Check(RowTexts(result, "registration") == status && !status.empty() && RowTexts(result, "tolerance").size() == 1U &&
            result.rows.size() <= kWpdAgentV3MaxRows, "the rows say the status lines of the window");
    }

    // Without a warning of the record: accepted, and the seam sentences of the gate come from the shared text when the gate asks for them.
    {
        auto none = NewResult();
        capture_detail::AddComposite(none, SavedReview(GateCase::under_tolerance, {}));
        Check(none.warnings.empty() && RowTexts(none, "warningNote").empty() && none.record.decision == WpdAgentV3RecordDecision::Accepted,
            "no warning in the record and none made: accepted");
        auto over = NewResult();
        capture_detail::AddComposite(over, SavedReview(GateCase::over_tolerance, {}));
        Check(over.warnings.size() == 1U && over.warnings.front().code == WpdAgentV3WarningCode::SeamDisplacement &&
            over.warnings.front().text == SeamBeyondToleranceWarningText() && over.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings,
            "over the tolerance: the displacement warning with the shared sentence");
        auto unmeasured = NewResult();
        capture_detail::AddComposite(unmeasured, SavedReview(GateCase::not_measured, {}));
        Check(unmeasured.warnings.size() == 1U && unmeasured.warnings.front().code == WpdAgentV3WarningCode::SeamUnmeasurable &&
            unmeasured.warnings.front().text == SeamNotMeasuredWarningText(), "not measured: the warning with the shared sentence");
        CheckResultRules(over, "over the tolerance");
        CheckResultRules(unmeasured, "not measured");
    }

    // A warning that only a warningNote row carries still makes the decision acceptedWithWarnings.
    {
        auto note_only = NewResult();
        capture_detail::AddComposite(note_only, SavedReview(GateCase::under_tolerance, {m2::WarningCode::seam_displacement}));
        Check(note_only.warnings.empty() && RowTexts(note_only, "warningNote").size() == 1U &&
            note_only.record.decision == WpdAgentV3RecordDecision::AcceptedWithWarnings, "a note only: accepted with warnings");
    }

    // The same code twice in the record: one warning, the two sentences joined.
    {
        auto saved = SavedReview(GateCase::under_tolerance, {m2::WarningCode::camera_tilt, m2::WarningCode::camera_tilt});
        saved.fixed_composite_registration->warnings[1].value = 2.0;
        const auto& record = *saved.fixed_composite_registration;
        auto twice = NewResult();
        capture_detail::AddComposite(twice, saved);
        Check(twice.warnings.size() == 1U && twice.warnings.front().text ==
            capture_detail::FitPipeText(RegistrationWarningLine(record.warnings[0], pair_review_detail::ContextOf(record)) + "\xE3\x80\x82" +
                RegistrationWarningLine(record.warnings[1], pair_review_detail::ContextOf(record))), "one code twice: one warning with both sentences");
        CheckResultRules(twice, "one code twice");
    }

    // The first row says a corrected composite when the photos corrected the position.
    {
        auto corrected = NewResult();
        capture_detail::AddComposite(corrected, SavedReview(GateCase::under_tolerance, {}, "corrected"));
        auto kept = NewResult();
        capture_detail::AddComposite(kept, SavedReview(GateCase::under_tolerance, {}, "kept-by-hand"));
        Check(!corrected.rows.empty() && corrected.rows.front().kind == "result" &&
            corrected.rows.front().text == capture_stage_text::DescribeResult(capture_stage_text::ResultReason::CorrectedComposite).front().text &&
            kept.rows.front().text == capture_stage_text::DescribeResult(capture_stage_text::ResultReason::Composite).front().text,
            "the first row says whether the photos corrected the position");
    }
}

void FitPipeTextKeepsTheRules() {
    namespace capture_detail = wpd_agent_still_capture_detail;
    const std::string letter = "\xE3\x81\x82";
    std::string long_text;
    for (int i = 0; i < 300; ++i) long_text += letter;
    // 300 characters of 3 bytes: cut at the last character boundary that leaves room for the 3 bytes of the ellipsis.
    const auto cut = capture_detail::FitPipeText(long_text);
    Check(cut.size() == 510U && cut.ends_with("\xE2\x80\xA6") && IsWpdAgentV3DisplayText(cut), "a long sentence is cut at a character boundary");
    std::string exact;
    for (int i = 0; i < 170; ++i) exact += letter;
    exact += "ab";
    Check(exact.size() == kWpdAgentMaxTextBytes && capture_detail::FitPipeText(exact) == exact, "a sentence of the limit is kept as it is");
    const auto one_over = capture_detail::FitPipeText(exact + "c");
    Check(one_over.size() <= kWpdAgentMaxTextBytes && one_over.ends_with("\xE2\x80\xA6") && IsWpdAgentV3DisplayText(one_over),
        "a sentence one byte over the limit is cut");
    const std::string fixed(capture_detail::kUnshowableText);
    Check(IsWpdAgentV3DisplayText(fixed), "the fixed sentence passes the rules");
    Check(capture_detail::FitPipeText("look at CAM-A") == fixed && capture_detail::FitPipeText("at 12:30") == fixed && capture_detail::FitPipeText("") == fixed,
        "a sentence the rules refuse becomes the fixed sentence");
    Check(capture_detail::FitPipeTextOrEmpty("look at CAM-B").empty() && capture_detail::FitPipeTextOrEmpty("a plain sentence") == "a plain sentence",
        "the same without the fixed sentence");
}

} // namespace

int main() {
    try {
        const wpd_agent_still_capture_detail::CaptureApartment apartment;
        PreflightApprovalAndVerifiedCapture();
        ProjectVerifiedComposite();
        EveryWarningOfTheRecordReachesTheResult();
        FitPipeTextKeepsTheRules();
    } catch (const std::exception& error) {
        std::cerr << "Stage 3 capture contracts: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
