// The camera agent's sinks of the recalibration (wpd_agent_recalibration_sinks.hpp), called directly on a record root and a settings folder
// that are made inside a temporary folder (the store's test answers for the known folder). No camera, no window, no pipe, and nothing outside
// the temporary folder is read or written.
//
//  - what the record sink writes: the five names of the job, once, under the run of the drawing's pair; nothing else
//  - what the confirmation sink writes: the mark of the candidate's profile only, the copy of the profile, the revision, the record of the
//    confirmation; the names are the ones of the condition writer's and of the mark
//  - the header of the product's boundaries reads on its own (its function is declared; it is not called: it needs a camera's lease)
//  - the places that the product's boundaries read are the root that their confirmation writes into (the one maker of the header,
//    SettingsRootOf) and the window's earlier records beside it; a root that cannot be made is nothing to read
#include "a0/m2/experimental/fixed_composite_condition_v2.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/wpd_agent_product_recalibration.hpp"
#include "a0/phase0/experimental/wpd_agent_recalibration_sinks.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include "a0/phase0/sha256_hex.hpp"
#include "record_root_test_seam.hpp"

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
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace rs = a0::phase0::record_store;
namespace seam = a0::phase0::record_store::test_seam;
namespace m2e = a0::m2::experimental;
using a0::phase0::experimental::FormatRecalibrationMark;
using a0::phase0::experimental::kRecalibrationCandidateProfileName;
using a0::phase0::experimental::kRecalibrationCandidateRevisionName;
using a0::phase0::experimental::kRecalibrationEstimateRecordName;
using a0::phase0::experimental::kRecalibrationMarkFolderName;
using a0::phase0::experimental::kRecalibrationReportName;
using a0::phase0::experimental::kRecalibrationSeamCropsName;
using a0::phase0::experimental::MakeWpdAgentProductRecalibrationBoundaries;
using a0::phase0::experimental::RecalibrationMarkFileName;
using a0::phase0::experimental::RecalibrationUnverifiedKind;
using a0::phase0::experimental::WpdAgentProductStillHost;
using a0::phase0::experimental::WpdAgentRecalibrationBoundaries;
using a0::phase0::experimental::WpdAgentRecalibrationConfirmSink;
using a0::phase0::experimental::WpdAgentRecalibrationRecordSink;
using a0::phase0::experimental::wpd_agent_recalibration_sinks_detail::FollowsRevisionInForce;

static_assert(std::is_same_v<decltype(&MakeWpdAgentProductRecalibrationBoundaries),
    WpdAgentRecalibrationBoundaries (*)(const rs::TrustedRecordRoot&, const WpdAgentProductStillHost&)>);

int failures = 0;
int checks = 0;

void Check(bool condition, std::string_view message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool Throws(const std::function<void()>& action) {
    try {
        action();
    } catch (...) {
        return true;
    }
    return false;
}

class Sandbox final {
public:
    Sandbox() {
        static std::atomic<unsigned long long> sequence{};
        parent_ = fs::absolute(fs::temp_directory_path()).lexically_normal();
        if (parent_.filename().empty()) parent_ = parent_.parent_path();
        root_ = parent_ / ("a0-recal-sinks-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
            std::to_string(++sequence));
        fs::create_directory(root_);
        base_ = root_ / "A0CameraStitcher";
        seam::SetKnownFolderBase(base_);
        seam::SetDriveType(3);
    }
    ~Sandbox() {
        std::error_code ignored;
        const fs::path normalized = fs::absolute(root_).lexically_normal();
        if (normalized.parent_path() == parent_ && !normalized.filename().empty()) fs::remove_all(normalized, ignored);
    }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;
    [[nodiscard]] const fs::path& Base() const noexcept { return base_; }

private:
    fs::path parent_, root_, base_;
};

std::vector<unsigned char> Bytes(std::string_view text) { return std::vector<unsigned char>(text.begin(), text.end()); }

std::vector<unsigned char> ReadAll(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void PlaceFile(const fs::path& path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

bool Exists(const fs::path& path) {
    std::error_code ignored;
    return fs::exists(fs::symlink_status(path, ignored));
}

// What is in a folder tree: every path under it and the bytes of every file.
std::map<std::string, std::string> Snapshot(const fs::path& directory) {
    std::map<std::string, std::string> result;
    std::error_code error;
    for (fs::recursive_directory_iterator iterator(directory, error), end; !error && iterator != end; iterator.increment(error)) {
        const std::string relative = iterator->path().lexically_relative(directory).generic_string();
        std::error_code type_error;
        if (iterator->is_directory(type_error)) {
            result[relative] = "dir";
        } else {
            const auto bytes = ReadAll(iterator->path());
            result[relative] = "file:" + std::string(bytes.begin(), bytes.end());
        }
    }
    return result;
}

rs::RecordRun MakeRun(const rs::TrustedRecordRoot& root, std::string_view id) {
    const auto checked = rs::RunId::Check(id);
    if (!checked) throw std::runtime_error("test run id");
    return rs::RecordRun::CreateExclusive(root, *checked);
}

// The five names of the job, with a different content each.
const std::vector<std::pair<std::string_view, std::string>>& JobRecords() {
    static const std::vector<std::pair<std::string_view, std::string>> records{
        {kRecalibrationReportName, "report"}, {kRecalibrationEstimateRecordName, "estimate"},
        {kRecalibrationCandidateProfileName, "profile"}, {kRecalibrationCandidateRevisionName, "revision"},
        {kRecalibrationSeamCropsName, "\x89PNG-bytes"}};
    return records;
}

std::vector<std::uint8_t> Octets(std::string_view text) { return std::vector<std::uint8_t>(text.begin(), text.end()); }

void TestRecordSink() {
    Sandbox sandbox;
    fs::create_directories(sandbox.Base());
    const rs::TrustedRecordRoot root = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(root);
    const rs::RecordRun run = MakeRun(root, "run-1700000000000-1");
    std::vector<std::string> lines;
    WpdAgentRecalibrationRecordSink sink(run, [&](std::string_view line) { lines.emplace_back(line); });
    const fs::path folder = run.Path() / "recalibration";

    // Nothing can be written before the folder is made.
    Check(Throws([&] { sink.WriteRecord(kRecalibrationReportName, Octets("x")); }), "a record before the folder is refused");
    Check(!Exists(folder), "and makes nothing");
    Check(Throws([&] { (void)sink.SampleReviewFolder(); }), "the sample's folder before the job's folder is refused");
    Check(!Exists(folder), "and makes nothing either");

    Check(sink.CreateStaging(), "the job's folder is made");
    Check(fs::is_directory(folder), "it is recalibration under the run");
    Check(!sink.CreateStaging(), "a folder that is there is not the job's (false)");

    for (const auto& [name, content] : JobRecords()) {
        sink.WriteRecord(name, Octets(content));
        Check(ReadAll(folder / std::string(name)) == Bytes(content), "the record is under recalibration with its own name: " + std::string(name));
    }
    const auto after_five = Snapshot(run.Path());
    Check(after_five.size() == 6, "the run holds recalibration and the five records and nothing else");
    for (const auto& [name, content] : JobRecords()) {
        (void)content;
        Check(Throws([&] { sink.WriteRecord(name, Octets("other")); }), "a record is never written twice: " + std::string(name));
    }
    Check(Snapshot(run.Path()) == after_five, "the second writes changed nothing");
    for (const char* other : {"confirmation.json", "other.json", "recalibration-report.png", "seam-crops.json", "..\\x.json", "a/b.json", "", "report"}) {
        Check(Throws([&] { sink.WriteRecord(other, Octets("x")); }), std::string("a name that is not one of the five is refused: ") + other);
    }
    Check(Snapshot(run.Path()) == after_five, "the refused names made nothing");

    Check(!sink.SampleOriginals("a", "b").has_value(), "the originals of the shots are not copied: a refusal");
    const fs::path review = sink.SampleReviewFolder();
    Check(review == folder / "review" && fs::is_directory(review), "the sample's folder is review under recalibration");
    Check(Throws([&] { (void)sink.SampleReviewFolder(); }), "a sample folder that is there is refused");

    const std::string hash(64, 'a');
    sink.Log("recalibration_confirmed=1 revision_sha256=" + hash + " sequence=2");
    sink.Log("not a hash: " + std::string(63, 'b') + " and abcdef12");
    sink.Log("long " + std::string(70, 'c'));
    Check(lines.size() == 3, "every line goes to the log");
    Check(lines[0] == "recalibration_confirmed=1 revision_sha256=aaaaaaaa sequence=2", "a SHA-256 in a line is cut to 8 digits");
    Check(lines[1] == "not a hash: " + std::string(63, 'b') + " and abcdef12", "shorter hex runs stay");
    Check(lines[2] == "long cccccccc", "a longer run is cut as well");
}

void TestRecordSinkOfAnotherRunLeavesTheFirst() {
    Sandbox sandbox;
    fs::create_directories(sandbox.Base());
    const rs::TrustedRecordRoot root = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(root);
    const rs::RecordRun first = MakeRun(root, "run-1700000000000-1");
    const rs::RecordRun second = MakeRun(root, "run-1700000000000-2");
    WpdAgentRecalibrationRecordSink one(first, nullptr);
    WpdAgentRecalibrationRecordSink two(second, nullptr);
    Check(one.CreateStaging() && two.CreateStaging(), "each run has its own folder");
    one.WriteRecord(kRecalibrationReportName, Octets("one"));
    Check(!Exists(second.Path() / "recalibration" / "recalibration-report.json"), "a record is written into the sink's own run only");
    two.Log("a line with no log function set");   // nothing happens
    Check(true, "a sink with no log takes a line");
}

void TestConfirmSink() {
    Sandbox sandbox;
    const fs::path phase0 = sandbox.Base() / "phase0";
    const fs::path revisions = phase0 / std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    PlaceFile(revisions / "r000001.json", "first");
    const rs::TrustedRecordRoot root = rs::TrustedRecordRoot::ForKnownFolder();
    (void)rs::EnsureRootFolders(root);
    const rs::RecordRun run = MakeRun(root, "run-1700000000000-1");
    const rs::TrustedSettingsRoot settings = rs::TrustedSettingsRoot::ForSameKnownFolder(root);

    const std::string profile_bytes = "{\"profile\":\"candidate\"}\n";
    const std::string profile_sha = a0::phase0::Sha256Hex(std::vector<unsigned char>(profile_bytes.begin(), profile_bytes.end()));
    const auto profile = rs::ProfileSha256::Check(profile_sha);
    Check(profile.has_value(), "the test profile hash is a hash");
    if (!profile) return;
    WpdAgentRecalibrationConfirmSink sink(settings, run, *profile, m2e::FixedCompositeBytesSha256);

    // The mark: only the candidate's own name.
    const std::string mark_name = *RecalibrationMarkFileName(profile_sha);
    const std::vector<std::uint8_t> mark = Octets(FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked));
    Check(Throws([&] { sink.PublishMark("0123456789abcdef.json", mark); }), "a mark of another profile is refused");
    Check(Throws([&] { sink.PublishMark("../" + mark_name, mark); }), "a name with a folder part is refused");
    Check(Throws([&] { sink.PublishMark(mark_name, Octets("other")); }), "bytes that are not a mark are refused");
    Check(Throws([&] { sink.PublishMark(mark_name, std::vector<std::uint8_t>{}); }), "an empty mark is refused");
    Check(Throws([&] { sink.PublishMark(mark_name, Octets(FormatRecalibrationMark(std::string(64, 'b'), RecalibrationUnverifiedKind::unchecked))); }),
        "the mark of another profile, under this profile's name, is refused");
    Check(Throws([&] { sink.PublishMark(mark_name, Octets(FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked) + "x")); }),
        "a mark with something after it is refused");
    Check(!Exists(phase0 / std::string(kRecalibrationMarkFolderName)), "a refused mark makes no folder");
    sink.PublishMark(mark_name, mark);
    Check(ReadAll(phase0 / std::string(kRecalibrationMarkFolderName) / mark_name) == mark, "the mark is under wpd-recalibration-marks");
    sink.PublishMark(mark_name, mark);   // the same bytes: done
    Check(Throws([&] { sink.PublishMark(mark_name, Octets("other")); }), "other bytes under the mark's name are refused");
    Check(Throws([&] { sink.PublishMark(mark_name, Octets(FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::none))); }),
        "a mark of another kind for the same profile is refused by the store");
    Check(ReadAll(phase0 / std::string(kRecalibrationMarkFolderName) / mark_name) == mark, "and the mark stays");

    // The copy of the profile: the name of the condition writer's.
    const std::string name = sink.PublishProfile(profile_bytes);
    Check(name == m2e::FixedCompositeProfileFileName(profile_sha), "the profile copy has the name that the condition writer gives it");
    Check(ReadAll(phase0 / name) == Bytes(profile_bytes), "and holds the bytes");
    Check(sink.PublishProfile(profile_bytes) == name, "the same profile again is done");

    // The revision: a condition that does not validate is refused before anything is written.
    const auto before_revision = Snapshot(revisions);
    Check(Throws([&] { sink.PublishRevision(m2e::FixedCompositeConditionV3{}); }), "a condition that does not validate is refused");
    Check(Snapshot(revisions) == before_revision, "and no revision is written");

    // The reading of the revision in force follows the reader of the stage 2 session: a first revision that is not a condition is refused.
    Check(Throws([&] { (void)sink.ReadActiveRevision(); }), "a revisions folder that holds something that is not a revision is not read over");

    // The record of the confirmation: beside the job's record, once.
    Check(Throws([&] { (void)sink.WriteConfirmationRecord(Octets("{}\n")); }), "no confirmation record without the job's folder");
    WpdAgentRecalibrationRecordSink record(run, nullptr);
    Check(record.CreateStaging(), "the job's folder is made");
    Check(sink.WriteConfirmationRecord(Octets("{\"confirmed\":true}\n")), "the confirmation record is kept");
    Check(ReadAll(run.Path() / "recalibration" / "confirmation.json") == Bytes("{\"confirmed\":true}\n"), "as confirmation.json under recalibration");
    Check(Throws([&] { (void)sink.WriteConfirmationRecord(Octets("other")); }), "and not twice");
}

// The sink asks again, at the write, whether the revision in force is the candidate's parent and the candidate's number the next one.
void TestFollowsRevisionInForce() {
    const std::string active(64, 'a');
    const std::string other(64, 'b');
    Check(FollowsRevisionInForce(active, 3, active, 2), "the parent in force and the next number: accepted");
    Check(!FollowsRevisionInForce(std::nullopt, 3, active, 2), "a candidate with no parent is refused");
    Check(!FollowsRevisionInForce(other, 3, active, 2), "a parent that is not the revision in force is refused");
    Check(!FollowsRevisionInForce(active, 2, active, 2), "the number of the revision in force again is refused");
    Check(!FollowsRevisionInForce(active, 4, active, 2), "a number that skips one is refused");
    Check(!FollowsRevisionInForce(active, 1, active, 2), "an earlier number is refused");
    Check(!FollowsRevisionInForce(std::string(), 3, active, 2), "an empty parent is refused");
}

// The entrance makes the names that the condition's and the mark's own functions make.
void TestNamesAgree() {
    Sandbox sandbox;
    const fs::path phase0 = sandbox.Base() / "phase0";
    const fs::path revisions = phase0 / std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    PlaceFile(revisions / "r000001.json", "first");
    const rs::TrustedRecordRoot root = rs::TrustedRecordRoot::ForKnownFolder();
    const rs::TrustedSettingsRoot settings = rs::TrustedSettingsRoot::ForSameKnownFolder(root);

    Check(m2e::kFixedCompositeRevisionFolderName == "wpd-fixed-composite-revisions", "the revisions folder is spelled as the entrance spells it");
    Check(kRecalibrationMarkFolderName == "wpd-recalibration-marks", "the marks folder is spelled as the entrance spells it");
    const std::vector<unsigned char> text = Bytes("{\"r\":2}\n");
    Check(rs::PublishRevisionExclusive(settings, *rs::RevisionNumber::Check(2), text) == rs::SettingsPublished::placed, "a revision is placed");
    Check(Exists(revisions / m2e::FixedCompositeRevisionFileName(2)), "r000002.json is the name of the condition writer's");
    Check(rs::PublishRevisionExclusive(settings, *rs::RevisionNumber::Check(3), text) == rs::SettingsPublished::placed, "revision 3 is placed");
    Check(Exists(revisions / m2e::FixedCompositeRevisionFileName(3)), "and r000003.json as well");

    const std::vector<unsigned char> profile = Bytes("{\"p\":1}\n");
    const std::string profile_sha = a0::phase0::Sha256Hex(profile);
    Check(rs::PublishProfileCopyExclusive(settings, profile) == m2e::FixedCompositeProfileFileName(profile_sha),
        "the profile copy has the name of the condition writer's");
    Check(Exists(phase0 / m2e::FixedCompositeProfileFileName(profile_sha)), "and is there under it");

    const auto hash = *rs::ProfileSha256::Check(profile_sha);
    Check(rs::PublishRecalibrationMarkExclusive(settings, hash, Bytes("{\"m\":1}\n")) == rs::SettingsPublished::placed, "a mark is placed");
    Check(Exists(phase0 / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile_sha)),
        "under the name that the mark gives itself");
}

// The places that the product's boundaries read (#439) come from the root that their confirmation writes into: the same function
// (SettingsRootOf) and the same type, on the test's known folder only. A root that cannot be made is nothing to read, and no other place.
void TestReadPlacesAreTheWrittenRoot() {
    namespace product = a0::phase0::experimental::wpd_agent_product_recalibration_detail;
    Sandbox sandbox;
    fs::create_directories(sandbox.Base());
    const rs::TrustedRecordRoot root = rs::TrustedRecordRoot::ForKnownFolder();
    const fs::path phase0 = sandbox.Base() / "phase0";

    Check(Throws([&] { (void)product::SettingsRootOf(root); }), "with no settings folder there is no root to write into");
    Check(!product::ReadPlacesOf(root).has_value(), "and no place to read");
    PlaceFile(phase0, "not a folder");
    Check(!product::ReadPlacesOf(root).has_value(), "a settings place that is a file is not read");
    std::error_code removed;
    (void)fs::remove(phase0, removed);
    Check(!removed && !Exists(phase0), "the file is taken away again");

    fs::create_directories(phase0);
    const auto places = product::ReadPlacesOf(root);
    Check(places.has_value(), "with the settings folder there, the places are found");
    if (!places) return;
    const rs::TrustedSettingsRoot written = product::SettingsRootOf(root);
    Check(places->settings == written.Path(), "the folder that is read is the root that the confirmation writes into");
    Check(places->settings == rs::TrustedSettingsRoot::ForSameKnownFolder(root).Path(), "which is the store's own root of the settings");
    Check(places->settings == phase0, "phase0 beside the records root, in the known folder");
    Check(places->earlier_records == sandbox.Base() / "wpd-pair-reviews", "the window's earlier records are wpd-pair-reviews in the same folder");
    Check(places->settings.parent_path() == root.Path().parent_path() && places->earlier_records.parent_path() == root.Path().parent_path(),
        "both places are in the folder that holds the records root");

    // What is written through that root is under the folder that is read.
    const std::string profile_sha(64, 'c');
    const auto profile = *rs::ProfileSha256::Check(profile_sha);
    const std::vector<unsigned char> mark = Bytes(FormatRecalibrationMark(profile_sha, RecalibrationUnverifiedKind::unchecked));
    Check(rs::PublishRecalibrationMarkExclusive(written, profile, mark) == rs::SettingsPublished::placed, "a mark is placed through the root");
    Check(ReadAll(places->settings / std::string(kRecalibrationMarkFolderName) / *RecalibrationMarkFileName(profile_sha)) == mark,
        "and it is under the folder that the desk reads");

    // A drive that is not a fixed one: the root is refused, so there is nothing to read either.
    seam::SetDriveType(4);
    Check(!product::ReadPlacesOf(root).has_value(), "a settings root on a drive that is not fixed is not read");
    seam::SetDriveType(3);
    Check(product::ReadPlacesOf(root).has_value(), "and is read again on a fixed drive");
}

}   // namespace

int main() {
    const std::pair<const char*, void (*)()> tests[] = {
        {"TestRecordSink", TestRecordSink},
        {"TestRecordSinkOfAnotherRunLeavesTheFirst", TestRecordSinkOfAnotherRunLeavesTheFirst},
        {"TestConfirmSink", TestConfirmSink},
        {"TestFollowsRevisionInForce", TestFollowsRevisionInForce},
        {"TestNamesAgree", TestNamesAgree},
        {"TestReadPlacesAreTheWrittenRoot", TestReadPlacesAreTheWrittenRoot},
    };
    for (const auto& [name, test] : tests) {
        try {
            test();
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL: " << name << " stopped with an exception: " << error.what() << '\n';
        }
    }
    std::cout << "agent recalibration sinks: " << checks << " checks, " << failures << " failed, 0 skipped\n";
    return failures == 0 ? 0 : 1;
}
