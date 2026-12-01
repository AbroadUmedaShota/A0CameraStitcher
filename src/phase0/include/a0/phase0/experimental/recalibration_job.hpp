#pragma once
// The window's side of the recalibration of camera B from one pair (#434; docs/design/recalibration-from-pair.md 2.2 to 2.8). Header only, no
// camera: the preview, the development command line and the tests include this file.
//
//  RecalibrationFolderSink  the record of a job kept as a real folder, with the files and the calls that the job always had
//  RunRecalibrationJob      the job (recalibration_job_core.hpp) with that sink; the name and the arguments are the ones the callers know
//  ConfirmRecalibration     the only function that writes into the settings folder: the profile copy first, then the revision, with the
//                           checks of the design (2.8), from the candidate that is in memory
//
// The job itself, its decisions and its types are in recalibration_job_core.hpp, which has no code that makes a file.
#include "a0/phase0/experimental/seam_crops_export.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include <cmath>
#include <filesystem>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

namespace recalibration_job_detail {
// A new file, written whole and flushed to the disk; nothing is replaced.
inline void WriteNew(const fs::path& path,const std::string& text){
    seam_crops_detail::WriteNewFileDurably(path,std::vector<std::uint8_t>(text.begin(),text.end()));
}
}

// ---- The job, with the record kept as a folder ----
// The record is the folder `staging`, made by the sink, with the files named in recalibration_job_core.hpp, the sample composite in `review`,
// and, when the job's originals are not named the way the review writer takes them, a copy of the two beside the record (`sample-originals`).
class RecalibrationFolderSink final : public RecalibrationRecordSink {
public:
    explicit RecalibrationFolderSink(std::filesystem::path staging):staging_(std::move(staging)){}
    bool CreateStaging() override{
        std::error_code made_ec;
        const bool made=std::filesystem::create_directory(staging_,made_ec);
        if(made_ec)throw std::filesystem::filesystem_error("the staging folder could not be made",staging_,made_ec);
        return made;
    }
    void WriteRecord(std::string_view name,const std::vector<std::uint8_t>& bytes) override{
        seam_crops_detail::WriteNewFileDurably(staging_/std::string(name),bytes);
    }
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const std::filesystem::path& original_a,const std::filesystem::path& original_b) override{
        namespace fs=std::filesystem;
        namespace rc=a0::m2::experimental::recalibration;
        const auto copies=staging_/"sample-originals";
        const auto copy_a=copies/recalibration_job_detail::CanonicalOriginalRelative(rc::kReferenceCamera);
        const auto copy_b=copies/recalibration_job_detail::CanonicalOriginalRelative(rc::kTargetCamera);
        fs::create_directories(copy_a.parent_path());fs::create_directories(copy_b.parent_path());
        fs::copy_file(original_a,copy_a);fs::copy_file(original_b,copy_b);
        return RecalibrationSampleOriginals{copy_a,copy_b};
    }
    std::filesystem::path SampleReviewFolder() override{return staging_/"review";}
    void Log(std::string line) override{lines_.push_back(std::move(line));}
    // The log lines that the job gave, in order. Taken once, after the job.
    std::vector<std::string> TakeLog(){return std::move(lines_);}
private:
    std::filesystem::path staging_;
    std::vector<std::string> lines_;
};

// The job with its record kept as the folder `request.staging_folder`, and its log lines in `log_lines` of the outcome. Programming errors
// throw std::invalid_argument, as RunRecalibrationJobCore does; nothing else throws.
[[nodiscard]] inline RecalibrationJobOutcome RunRecalibrationJob(const RecalibrationJobRequest& request){
    RecalibrationFolderSink sink(request.staging_folder);
    auto outcome=RunRecalibrationJobCore(request,sink);
    outcome.log_lines=sink.TakeLog();
    return outcome;
}

// ---- The confirmation ----
struct RecalibrationConfirmOptions {
    // The person saw the warning of an unchecked calibration and decided to use it. Required for `usable_unverified`.
    bool acknowledge_unverified{false};
};
struct RecalibrationConfirmResult {
    bool written{};
    bool unverified{};                 // what was written (or would have been) is an unchecked calibration
    std::string reason;                // ASCII code of what stopped it; empty when written
    std::string message;               // UTF-8 Japanese, for the screen
    std::string revision_sha256;
    std::uint32_t sequence{};
    std::vector<std::string> log_lines;
};

// The only writer of the settings folder, in the order of the design (2.8): (1) the revision in force must be the candidate's parent,
// (2) the profile copy, (3) the revision, (4) read it back. What is written is the candidate in memory; the staging folder is not read.
// Nothing is removed on a failure: a profile copy that stays is named by its content and does no harm, a revision that was not made
// leaves the earlier one in force. A second call with the same outcome stops at (1): the revision in force is no longer the parent.
[[nodiscard]] inline RecalibrationConfirmResult ConfirmRecalibration(const RecalibrationJobOutcome& outcome,const std::filesystem::path& settings_folder,
    const a0::m2::experimental::FixedCompositeSha256& hash,const RecalibrationConfirmOptions& options={}){
    using namespace recalibration_job_detail;
    if(!hash)throw std::invalid_argument("no SHA-256 provider");
    RecalibrationConfirmResult result;
    result.unverified=outcome.unverified();
    const auto stopped=[&](const char* reason){
        result.written=false;result.reason=reason;result.message=RecalibrationNotConfirmedText(reason);
        result.log_lines.push_back("recalibration_confirmed=0 reason="+std::string(reason));
        return result;
    };
    if(!outcome.ready || !outcome.candidate || outcome.verdict==RecalibrationVerdict::unusable)return stopped("not-usable");
    if(outcome.unverified() && !options.acknowledge_unverified)return stopped("not-acknowledged");
    const auto& candidate=*outcome.candidate;
    const auto& parent=candidate.condition.revision.parent_sha256;
    if(!parent || *parent!=outcome.parent_sha256)return stopped("not-usable");
    const auto revisions=settings_folder/std::string(m2e::kFixedCompositeRevisionFolderName);

    // (1) The revision in force is the one the candidate was made from.
    try{
        const auto active=m2e::LoadActiveFixedCompositeRevisionV3(revisions,hash);
        if(!active || active->file_sha256!=*parent || active->condition.revision.sequence+1!=candidate.condition.revision.sequence)return stopped("condition-changed");
    }catch(const std::exception&){return stopped("condition-changed");}

    // What is written is what was checked: the text and the profile are the ones the candidate's hashes name.
    try{
        if(m2e::FormatFixedCompositeConditionV3(candidate.condition)+"\n"!=candidate.text || Sha(hash,candidate.text)!=candidate.sha256 ||
            Sha(hash,candidate.profile_bytes)!=candidate.condition.source.profile_file_sha256)return stopped("write-failed");
    }catch(const std::exception&){return stopped("write-failed");}

    // (2) The profile copy (a new file named by its content; the same bytes already there count as done; other bytes are refused).
    try{
        const auto name=m2e::CopyFixedCompositeProfile(settings_folder,candidate.profile_bytes,hash);
        if(name!=candidate.profile_name || name!=candidate.condition.source.profile_file)return stopped("write-failed");
    }catch(const std::exception&){return stopped("write-failed");}

    // (3) The revision (an exclusive partial, read back, a rename that does not replace).
    try{m2e::WriteFixedCompositeConditionV3(revisions,candidate.condition);}
    catch(const std::exception&){return stopped("write-failed");}

    // (4) Read back: the revision in force is the candidate.
    try{
        const auto after=m2e::LoadActiveFixedCompositeRevisionV3(revisions,hash);
        if(!after || after->file_sha256!=candidate.sha256 || after->condition.revision.sequence!=candidate.condition.revision.sequence)return stopped("readback-failed");
    }catch(const std::exception&){return stopped("readback-failed");}

    result.written=true;result.sequence=candidate.condition.revision.sequence;result.revision_sha256=candidate.sha256;
    const auto kind=RecalibrationUnverifiedKindOf(outcome.verdict,outcome.findings);
    result.message=RecalibrationConfirmedText(result.sequence,kind);
    result.log_lines.push_back("recalibration_confirmed=1 sequence="+std::to_string(result.sequence)+" unverified="+(result.unverified?"1":"0")+
        " acknowledged="+(options.acknowledge_unverified?"1":"0")+" revision_sha256="+result.revision_sha256);
    // The mark of an unchecked calibration is kept beside the report, in the staging folder (the condition's format has no place for it).
    if(!outcome.staging_folder.empty()){
        try{
            std::ostringstream s;
            s<<"{\"schema\":\"a0.pair-recalibration-confirmation.v1\",\"pairId\":"<<Esc(outcome.pair_id)<<",\"referenceCamera\":"<<Esc(rc::kReferenceCamera)<<",\"targetCamera\":"<<Esc(rc::kTargetCamera)
             <<",\"sequence\":"<<result.sequence
             <<",\"revisionSha256\":"<<Esc(result.revision_sha256)<<",\"parentSha256\":"<<Esc(*parent)<<",\"verdict\":"<<Esc(RecalibrationVerdictCode(outcome.verdict))
             <<",\"unverified\":"<<Bool(result.unverified)<<",\"unverifiedKind\":"<<Esc(RecalibrationUnverifiedKindCode(kind));
            // What the person looked at when deciding on a seam that does not reach its line: the numbers, as they were shown.
            const auto& gate_facts=outcome.facts.gate;
            if(kind==RecalibrationUnverifiedKind::line_not_met && gate_facts.maximum_px && std::isfinite(*gate_facts.maximum_px) && std::isfinite(gate_facts.limit_px)){
                s<<",\"seamMaximumPx\":"<<Num(*gate_facts.maximum_px)<<",\"seamLimitPx\":"<<Num(gate_facts.limit_px);
                if(std::isfinite(gate_facts.pitch_mm))s<<",\"pitchMm\":"<<Num(gate_facts.pitch_mm);
            }
            s<<",\"acknowledged\":"<<Bool(options.acknowledge_unverified)<<"}\n";
            WriteNew(outcome.staging_folder/"confirmation.json",s.str());
        }catch(const std::exception&){result.log_lines.push_back("recalibration_confirmation_record_written=0");}
    }
    return result;
}
}
