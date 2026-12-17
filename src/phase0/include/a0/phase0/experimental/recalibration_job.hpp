#pragma once
// The window's side of the recalibration of camera B from one pair (#434; docs/design/recalibration-from-pair.md 2.2 to 2.8). Header only, no
// camera: the preview, the development command line and the tests include this file.
//
//  RecalibrationFolderSink  the record of a job kept as a real folder, with the files and the calls that the job always had
//  RunRecalibrationJob      the job (recalibration_job_core.hpp) with that sink; the name and the arguments are the ones the callers know
//  RecalibrationFolderConfirmSink  the settings folder as a real folder: the profile copy, the revision and the mark, with the writers that
//                           the window always had
//  ConfirmRecalibration     the confirmation (recalibration_confirm_core.hpp) with that sink; the name and the arguments are the ones the
//                           callers know. The only function of the window that writes into the settings folder
//
// The job itself, its decisions and its types are in recalibration_job_core.hpp, and the decisions of the confirmation are in
// recalibration_confirm_core.hpp; neither has code that makes a file.
#include "a0/phase0/experimental/seam_crops_export.hpp"
#include "a0/phase0/experimental/recalibration_confirm_core.hpp"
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
        const auto copies=staging_/"sample-originals";
        // The originals are in alias order (the camera A's first) whatever the placement: each is kept under its own alias.
        const auto copy_a=copies/recalibration_job_detail::CanonicalOriginalRelative(a0::m2::experimental::kRigCameraA);
        const auto copy_b=copies/recalibration_job_detail::CanonicalOriginalRelative(a0::m2::experimental::kRigCameraB);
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

// ---- The confirmation, with the settings kept as a folder ----
// The settings folder is the one the caller names (the caller works it out from the application's own known folder; a test passes a copy).
// What each function does is what the window's confirmation always did: the profile copy by CopyFixedCompositeProfile, the revision by
// WriteFixedCompositeConditionV3 into the revisions folder, the record of the confirmation as a new file beside the job's record. The mark is
// a new file in its own folder beside the revisions folder.
class RecalibrationFolderConfirmSink final : public RecalibrationConfirmSink {
public:
    // `record_folder`: where the job's record is (the staging folder of the outcome); empty when the confirmation has no record to sit beside.
    RecalibrationFolderConfirmSink(std::filesystem::path settings,std::filesystem::path record_folder,a0::m2::experimental::FixedCompositeSha256 hash):
        settings_(std::move(settings)),record_(std::move(record_folder)),hash_(std::move(hash)){}
    std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> ReadActiveRevision() override{
        return a0::m2::experimental::LoadActiveFixedCompositeRevisionV3(
            settings_/std::string(a0::m2::experimental::kFixedCompositeRevisionFolderName),hash_);
    }
    void PublishMark(std::string_view name,const std::vector<std::uint8_t>& bytes) override{
        namespace fs=std::filesystem;
        const auto folder=settings_/std::string(kRecalibrationMarkFolderName);
        fs::create_directories(folder);
        const auto file=folder/std::string(name);
        std::error_code status_ec;
        const auto status=fs::symlink_status(file,status_ec);
        if(!status_ec && status.type()!=fs::file_type::not_found){
            // There is something under the name: the same bytes are done, anything else is refused and left as it is.
            const auto there=recalibration_job_detail::ReadPlainFile(file,kMaximumRecalibrationMarkBytes);
            if(there && *there==bytes)return;
            throw std::runtime_error("a mark with other bytes is already there");
        }
        seam_crops_detail::WriteNewFileDurably(file,bytes);
    }
    std::string PublishProfile(const std::string& profile_bytes) override{
        return a0::m2::experimental::CopyFixedCompositeProfile(settings_,profile_bytes,hash_);
    }
    void PublishRevision(const a0::m2::experimental::FixedCompositeConditionV3& condition) override{
        a0::m2::experimental::WriteFixedCompositeConditionV3(settings_/std::string(a0::m2::experimental::kFixedCompositeRevisionFolderName),condition);
    }
    bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes) override{
        if(record_.empty())return false;
        seam_crops_detail::WriteNewFileDurably(record_/"confirmation.json",bytes);
        return true;
    }
private:
    std::filesystem::path settings_,record_;
    a0::m2::experimental::FixedCompositeSha256 hash_;
};

// The only writer of the settings folder of the window, in the order of the design (2.8): (1) the revision in force must be the candidate's
// parent, (2) the profile copy, (3) the revision, (4) read it back. What is written is the candidate in memory; the staging folder is not
// read. Nothing is removed on a failure: a profile copy that stays is named by its content and does no harm, a revision that was not made
// leaves the earlier one in force. A second call with the same outcome stops at (1): the revision in force is no longer the parent.
// The decisions are RunRecalibrationConfirmCore's. The confirmation keeps the mark (RecalibrationMarkWrite::keep): it is placed first, and a
// revision is never written without it. What else it writes into the settings folder and into the record is what it wrote before the core was
// split out.
[[nodiscard]] inline RecalibrationConfirmResult ConfirmRecalibration(const RecalibrationJobOutcome& outcome,const std::filesystem::path& settings_folder,
    const a0::m2::experimental::FixedCompositeSha256& hash,const RecalibrationConfirmOptions& options={}){
    RecalibrationFolderConfirmSink sink(settings_folder,outcome.staging_folder,hash);
    return RunRecalibrationConfirmCore(outcome,hash,options,RecalibrationMarkWrite::keep,sink);
}
}
