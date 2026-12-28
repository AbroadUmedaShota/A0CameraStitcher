#pragma once
// The camera agent's side of the recalibration (#434, #351): where the job's record and the confirmation's writes go. Header only. The job core
// (recalibration_job_core.hpp) and the confirmation core (recalibration_confirm_core.hpp) decide and ask a sink to keep what they made; these
// two sinks keep it through the entrances of the capture record store and nothing else:
//
//  WpdAgentRecalibrationRecordSink   the record of one job, in the run of the drawing's pair: the folder recalibration with the five records
//                                    (WriteRunFileExclusive) and the folder recalibration/review for the sample composite
//  WpdAgentRecalibrationConfirmSink  the settings folder: the mark, the copy of the profile and the revision (agent_settings.hpp), and the
//                                    record of the confirmation beside the job's record
//
// This file calls no file function of the system and takes no path to write to: a record is a name that the job gives (one of five) and its
// bytes; a settings file is a number or a hash and its bytes. The window's sinks (recalibration_job.hpp) keep the same records under the
// same names, with the same bytes, as folders.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_mark.hpp"
#include "a0/phase0/record_store/agent_records.hpp"
#include "a0/phase0/record_store/agent_settings.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

// What the entrance writes is what the readers take: a revision, a copy of a profile or a mark that the entrance places is never larger
// than the limit of its reader, so the files that the entrance makes can all be read.
static_assert(record_store::kMaximumRevisionBytes <= a0::m2::experimental::kMaximumFixedCompositeConditionV3Bytes,
    "the entrance takes revisions that the reader of the condition would refuse");
static_assert(record_store::kMaximumProfileCopyBytes <= a0::m2::experimental::kMaximumFixedCompositeProfileBytes,
    "the entrance takes profile copies that the reader of the profile would refuse");
static_assert(record_store::kMaximumMarkBytes <= kMaximumRecalibrationMarkBytes,
    "the entrance takes marks that the reader of the mark would refuse");

namespace wpd_agent_recalibration_sinks_detail {

// The name of one of the five records of a job, split into the checked name and the suffix that the record store takes. Anything else is
// refused: the job writes these five and no other.
struct RecordName {
    record_store::SafeName stem;
    record_store::FileSuffix suffix;
};
[[nodiscard]] inline std::optional<RecordName> RecordNameOf(std::string_view name) {
    constexpr std::string_view kJson = ".json";
    constexpr std::string_view kPng = ".png";
    const bool known = name == kRecalibrationReportName || name == kRecalibrationEstimateRecordName ||
        name == kRecalibrationCandidateProfileName || name == kRecalibrationCandidateRevisionName || name == kRecalibrationSeamCropsName;
    if (!known) return std::nullopt;
    const bool json = name.ends_with(kJson);
    const bool png = name.ends_with(kPng);
    if (!json && !png) return std::nullopt;
    const auto stem = record_store::SafeName::Check(name.substr(0, name.size() - (json ? kJson.size() : kPng.size())));
    if (!stem) return std::nullopt;
    return RecordName{*stem, json ? record_store::FileSuffix::json : record_store::FileSuffix::png};
}

// A log line with every run of 64 or more hex digits (a SHA-256) cut to its first 8 digits: a hash is never in the log in full.
[[nodiscard]] inline std::string ShortenHashes(std::string_view line) {
    const auto is_hex = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); };
    std::string result;
    result.reserve(line.size());
    for (std::size_t i = 0; i < line.size();) {
        if (!is_hex(line[i])) {
            result.push_back(line[i++]);
            continue;
        }
        std::size_t end = i;
        while (end < line.size() && is_hex(line[end])) ++end;
        const std::size_t length = end - i;
        result.append(line.substr(i, length >= 64 ? 8 : length));
        i = end;
    }
    return result;
}

// True when the revision in force (the SHA-256 of its file and its number) is the parent that the candidate names and the candidate's number
// is the next one. The confirmation core asks the same of the sink's own reading before it writes; the sink asks it again at the write.
[[nodiscard]] inline bool FollowsRevisionInForce(const std::optional<std::string>& candidate_parent_sha256, std::uint32_t candidate_sequence,
    std::string_view active_sha256, std::uint32_t active_sequence) {
    return candidate_parent_sha256.has_value() && *candidate_parent_sha256 == active_sha256 && active_sequence + 1 == candidate_sequence;
}

}   // namespace wpd_agent_recalibration_sinks_detail

// The one write of a revision by the camera agent, as the window's writer writes it: the text is the condition formatted (which validates it)
// and a newline, and it must read back as the same text. The revision in force (read here, at the write, from the revisions folder of the
// settings folder) must be the one that the condition names as its parent, and the condition's number the next one. The store places it as a
// new revision file; one that is there is never replaced. Returns the text that was placed. The confirmation of a calibration and the keeping
// of a position set by hand (#471) both write through this and through nothing else.
inline std::string PublishWpdAgentRevision(const record_store::TrustedSettingsRoot& settings,
    const a0::m2::experimental::FixedCompositeSha256& hash, const a0::m2::experimental::FixedCompositeConditionV3& condition) {
    namespace m2e = a0::m2::experimental;
    std::string text = m2e::FormatFixedCompositeConditionV3(condition) + "\n";
    if (m2e::FormatFixedCompositeConditionV3(m2e::ParseFixedCompositeConditionV3(text)) + "\n" != text)
        throw std::runtime_error("the revision does not read back as the same text");
    const auto number = record_store::RevisionNumber::Check(condition.revision.sequence);
    if (!number) throw std::invalid_argument("the revision number is outside 1..999999");
    const auto active = m2e::LoadActiveFixedCompositeRevisionV3(
        settings.Path() / std::string(m2e::kFixedCompositeRevisionFolderName), hash);
    if (!active || !wpd_agent_recalibration_sinks_detail::FollowsRevisionInForce(condition.revision.parent_sha256, condition.revision.sequence,
            active->file_sha256, active->condition.revision.sequence))
        throw std::runtime_error("the revision in force is not the parent of this revision");
    if (record_store::PublishRevisionExclusive(settings, *number, std::vector<unsigned char>(text.begin(), text.end())) !=
        record_store::SettingsPublished::placed)
        throw std::runtime_error("the revision is there already");
    return text;
}

// The record of one job. `drawing_run` is the run of the drawing's pair (the second shot of the calibration).
class WpdAgentRecalibrationRecordSink final : public RecalibrationRecordSink {
public:
    WpdAgentRecalibrationRecordSink(record_store::RecordRun drawing_run, std::function<void(std::string_view)> log)
        : run_(std::move(drawing_run)), log_(std::move(log)) {}

    // Makes recalibration under the run. false: it is there already; a folder that appeared since the job looked is not the job's.
    bool CreateStaging() override { return record_store::CreateRunPartExclusive(run_, record_store::RunPart::recalibration); }

    // One of the five names of the job, once. A name that is there is never replaced (the store refuses it); a name of another kind is refused.
    void WriteRecord(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        const auto record = wpd_agent_recalibration_sinks_detail::RecordNameOf(name);
        if (!record) throw std::invalid_argument("not a record of the recalibration job");
        record_store::WriteRunFileExclusive(run_, record_store::RunPart::recalibration, std::nullopt, record->stem, record->suffix, bytes);
    }

    // The originals of the Agent's shots are named the way the review writer takes them (capture/<alias>/original.jpg), so this is not asked
    // in practice; when it is, the answer is a refusal and the job makes no sample.
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const std::filesystem::path&, const std::filesystem::path&) override {
        return std::nullopt;
    }

    // Makes review under recalibration and gives its place, for the review writer's own guarded code to write the sample composite into and
    // for the seam crops to be read from. A folder that is there already is refused.
    std::filesystem::path SampleReviewFolder() override {
        if (!record_store::CreateRunPartExclusive(run_, record_store::RunPart::recalibration_review))
            throw std::runtime_error("the folder of the sample is there already");
        return run_.Path() / "recalibration" / "review";
    }

    // The job's line, with every SHA-256 in it cut to 8 digits, to the Agent's log.
    void Log(std::string line) override {
        if (log_) log_(wpd_agent_recalibration_sinks_detail::ShortenHashes(line));
    }

private:
    record_store::RecordRun run_;
    std::function<void(std::string_view)> log_;
};

// The confirmation's writes. `candidate_profile` is the SHA-256 of the profile of the candidate that is being confirmed: the mark is keyed by
// it, and no other mark can be placed through this sink.
class WpdAgentRecalibrationConfirmSink final : public RecalibrationConfirmSink {
public:
    WpdAgentRecalibrationConfirmSink(record_store::TrustedSettingsRoot settings, record_store::RecordRun drawing_run,
        record_store::ProfileSha256 candidate_profile, a0::m2::experimental::FixedCompositeSha256 hash)
        : settings_(std::move(settings)), run_(std::move(drawing_run)), profile_(std::move(candidate_profile)), hash_(std::move(hash)) {}

    // The revision in force, read from the revisions folder of the settings folder (the reader of the stage 2 session).
    std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> ReadActiveRevision() override {
        return a0::m2::experimental::LoadActiveFixedCompositeRevisionV3(
            settings_.Path() / std::string(a0::m2::experimental::kFixedCompositeRevisionFolderName), hash_);
    }

    // The mark of the candidate's profile. The name is the one that the mark has for that profile; any other name is refused, and so are bytes
    // that the reader of the mark would not read for that profile. The same bytes already there are done; other bytes make the store refuse.
    void PublishMark(std::string_view name, const std::vector<std::uint8_t>& bytes) override {
        const auto expected = RecalibrationMarkFileName(profile_.Str());
        if (!expected || name != *expected) throw std::invalid_argument("not the mark of the candidate's profile");
        if (!ReadRecalibrationMarkRecord(std::string(bytes.begin(), bytes.end()), profile_.Str()))
            throw std::invalid_argument("not a mark that the reader would read for the candidate's profile");
        (void)record_store::PublishRecalibrationMarkExclusive(settings_, profile_, bytes);
    }

    // The copy of the profile, named by its content. Returns that name.
    std::string PublishProfile(const std::string& profile_bytes) override {
        return record_store::PublishProfileCopyExclusive(settings_, std::vector<unsigned char>(profile_bytes.begin(), profile_bytes.end()));
    }

    // The revision, through the one write of a revision above (PublishWpdAgentRevision): formatted and read back, the revision in force asked
    // again at the write to be the parent that the condition names, placed as a new file and never replaced.
    void PublishRevision(const a0::m2::experimental::FixedCompositeConditionV3& condition) override {
        (void)PublishWpdAgentRevision(settings_, hash_, condition);
    }

    // confirmation.json beside the job's record (recalibration under the drawing's run), once.
    bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes) override {
        const auto name = record_store::SafeName::Check("confirmation");
        if (!name) throw std::logic_error("the name of the confirmation record is not a safe name");
        record_store::WriteRunFileExclusive(run_, record_store::RunPart::recalibration, std::nullopt, *name, record_store::FileSuffix::json, bytes);
        return true;
    }

private:
    record_store::TrustedSettingsRoot settings_;
    record_store::RecordRun run_;
    record_store::ProfileSha256 profile_;
    a0::m2::experimental::FixedCompositeSha256 hash_;
};

}   // namespace a0::phase0::experimental
