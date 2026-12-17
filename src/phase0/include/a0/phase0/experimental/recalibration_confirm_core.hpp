#pragma once
// The confirmation of the recalibration of camera B (#434; docs/design/recalibration-from-pair.md 2.8). Header only, no window and no camera:
// the preview, the development command line, the tests and the camera program run the same code.
//
//  RunRecalibrationConfirmCore  decides whether a candidate may be written and in what order: the checks first, then the mark of the
//                               calibration, the profile copy, the revision and the read back, then the record of the confirmation. It
//                               writes nothing itself: every write goes through a RecalibrationConfirmSink.
//
// The core makes, writes, copies and removes no file. A write is a name or a record and its bytes, handed to the sink; where it goes (a
// folder that a path names, or a root that only an entrance may open) is the sink's own. No function of the sink takes a path, and the
// place of the settings is not worked out here: the sink is made by a caller that was given it (from the application's own known folder,
// as everything else is found).
//
// What stays as it was in the confirmation of the window (recalibration_job.hpp, which now calls this core):
//  - the checks and their codes: not-usable, not-acknowledged, condition-changed, write-failed, readback-failed, in that order of
//    appearance, and the sentences and log lines that go with them;
//  - the order of the writes: profile copy, revision, read back. Nothing is removed when a step fails: a profile copy that stays is named by
//    its content and does no harm, and a revision that was not made leaves the earlier one in force;
//  - what is written is the candidate in memory (its text and profile bytes are checked against the hashes that the candidate names);
//  - the record of the confirmation (a0.pair-recalibration-confirmation.v1) that is kept beside the job's record.
// What is new is the mark (recalibration_mark.hpp): a small record, written before the profile copy and the revision, that says how the
// calibration was checked. `RecalibrationMarkWrite` says whether this confirmation writes it. A confirmation that writes no mark is the
// window's of today; the entrance that has the mark in its rules asks for `keep`.
//
// The SHA-256 provider is a parameter, as in the job.
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_mark.hpp"
#include <cmath>
#include <cstdint>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace a0::phase0::experimental {

struct RecalibrationConfirmOptions {
    // The person saw the warning of an unchecked calibration and decided to use it. Required for `usable_unverified`.
    bool acknowledge_unverified{false};
    // The placement in force now (#463), when the caller knows it. Set and not the placement of the candidate: the cameras were moved on the screen
    // since the job began, so the candidate was made for another placement, and the confirmation stops with kPlacementChangedCode (nothing is written,
    // and the revision in force stays). Absent: not checked here (the placement of today's window, which has no way to change it).
    std::optional<a0::m2::experimental::RigPlacement> rig_layout_now;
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

// Whether the confirmation writes the mark of the calibration. No default: the caller says it.
//  keep  the mark is placed first; when it cannot be placed, nothing else is written
//  skip  no mark (the confirmation of the development window before it reads the mark)
enum class RecalibrationMarkWrite {keep,skip};

// What the confirmation needs from the place that keeps the settings. A sink throws std::exception when it cannot do what it was asked; the
// core turns that into a stop with a code (and nothing after it is written). No function takes a path to write to: a mark is a name and its
// bytes, a profile is its bytes, a revision is the record that was checked, and where each goes is the sink's own.
class RecalibrationConfirmSink {
public:
    RecalibrationConfirmSink()=default;
    RecalibrationConfirmSink(const RecalibrationConfirmSink&)=delete;
    RecalibrationConfirmSink& operator=(const RecalibrationConfirmSink&)=delete;
    virtual ~RecalibrationConfirmSink()=default;
    // The revision in force: the highest of an unbroken chain, with its file's SHA-256. Empty when there is none. Throws when the chain is
    // broken or cannot be read. A read; it makes nothing.
    virtual std::optional<a0::m2::experimental::LoadedFixedCompositeConditionV3> ReadActiveRevision()=0;
    // Places the mark `name` (recalibration_mark.hpp) with `bytes`: not there, it is made; there with the same bytes, it is done; there with
    // other bytes, it throws and the file is left as it is. Asked only when the confirmation keeps the mark.
    virtual void PublishMark(std::string_view name,const std::vector<std::uint8_t>& bytes)=0;
    // Places the copy of the profile and returns its name (named by its content). The same bytes already there are done; other bytes under
    // that name make it throw.
    virtual std::string PublishProfile(const std::string& profile_bytes)=0;
    // Places the revision as a new revision file. Never replaces; throws when it is there, when the one before it is not, or when it cannot
    // be written and read back.
    virtual void PublishRevision(const a0::m2::experimental::FixedCompositeConditionV3& condition)=0;
    // Keeps the record of the confirmation beside the job's record. false: the sink has no place for it and nothing was tried. Throws when it
    // tried and failed.
    virtual bool WriteConfirmationRecord(const std::vector<std::uint8_t>& bytes)=0;
};

// The only function that decides a confirmation. The order of the design (2.8), with the mark in front of the writes:
// (1) the revision in force must be the candidate's parent, (2) the mark (when kept), (3) the profile copy, (4) the revision,
// (5) read it back, (6) the record of the confirmation. What is written is the candidate in memory. Nothing is removed on a failure. A
// second call with the same outcome stops at (1): the revision in force is no longer the parent. Programming errors (no SHA-256 provider)
// throw std::invalid_argument; nothing else throws.
[[nodiscard]] inline RecalibrationConfirmResult RunRecalibrationConfirmCore(const RecalibrationJobOutcome& outcome,
    const a0::m2::experimental::FixedCompositeSha256& hash,const RecalibrationConfirmOptions& options,RecalibrationMarkWrite mark,
    RecalibrationConfirmSink& sink){
    namespace m2e=a0::m2::experimental;
    namespace rc=a0::m2::experimental::recalibration;
    using recalibration_job_detail::Bytes;
    using recalibration_job_detail::Esc;
    using recalibration_job_detail::Num;
    using recalibration_job_detail::Bool;
    using recalibration_job_detail::Sha;
    if(!hash)throw std::invalid_argument("no SHA-256 provider");
    RecalibrationConfirmResult result;
    result.unverified=outcome.unverified();
    const auto stopped=[&](const char* reason){
        result.written=false;result.reason=reason;result.message=RecalibrationNotConfirmedText(reason);
        result.log_lines.push_back("recalibration_confirmed=0 reason="+std::string(reason));
        return result;
    };
    if(!outcome.ready || !outcome.candidate || (outcome.verdict!=RecalibrationVerdict::usable && outcome.verdict!=RecalibrationVerdict::usable_unverified))return stopped("not-usable");
    if(outcome.unverified() && !options.acknowledge_unverified)return stopped("not-acknowledged");
    const auto& candidate=*outcome.candidate;
    const auto& parent=candidate.condition.revision.parent_sha256;
    if(!parent || *parent!=outcome.parent_sha256)return stopped("not-usable");
    // The cameras of the candidate are the ones that are placed now (a swap or a turn since the job began makes the candidate wrong for the screen).
    const auto candidate_placement=m2e::PlacementOfCondition(candidate.condition);
    if(options.rig_layout_now && *options.rig_layout_now!=candidate_placement)return stopped(m2e::kPlacementChangedCode.data());

    // (1) The revision in force is the one the candidate was made from.
    try{
        const auto active=sink.ReadActiveRevision();
        if(!active || active->file_sha256!=*parent || active->condition.revision.sequence+1!=candidate.condition.revision.sequence)return stopped("condition-changed");
    }catch(const std::exception&){return stopped("condition-changed");}

    // What is written is what was checked: the text and the profile are the ones the candidate's hashes name.
    try{
        if(m2e::FormatFixedCompositeConditionV3(candidate.condition)+"\n"!=candidate.text || Sha(hash,candidate.text)!=candidate.sha256 ||
            Sha(hash,candidate.profile_bytes)!=candidate.condition.source.profile_file_sha256)return stopped("write-failed");
    }catch(const std::exception&){return stopped("write-failed");}

    const auto kind=RecalibrationUnverifiedKindOf(outcome.verdict,outcome.findings);

    // (2) The mark of the calibration, before anything that a reader could find: a revision with no mark is never written. A profile copy
    // that stays after a stop later on is named by its content, and a mark that stays names a profile that no revision uses.
    if(mark==RecalibrationMarkWrite::keep){
        try{
            const auto& profile_sha256=candidate.condition.source.profile_file_sha256;
            const auto name=RecalibrationMarkFileName(profile_sha256);
            if(!name)return stopped("write-failed");
            sink.PublishMark(*name,Bytes(FormatRecalibrationMark(profile_sha256,kind)));
        }catch(const std::exception&){return stopped("write-failed");}
    }

    // (3) The profile copy (a new file named by its content; the same bytes already there count as done; other bytes are refused).
    try{
        const auto name=sink.PublishProfile(candidate.profile_bytes);
        if(name!=candidate.profile_name || name!=candidate.condition.source.profile_file)return stopped("write-failed");
    }catch(const std::exception&){return stopped("write-failed");}

    // (4) The revision (written whole, read back, never replacing).
    try{sink.PublishRevision(candidate.condition);}
    catch(const std::exception&){return stopped("write-failed");}

    // (5) Read back: the revision in force is the candidate.
    try{
        const auto after=sink.ReadActiveRevision();
        if(!after || after->file_sha256!=candidate.sha256 || after->condition.revision.sequence!=candidate.condition.revision.sequence)return stopped("readback-failed");
    }catch(const std::exception&){return stopped("readback-failed");}

    result.written=true;result.sequence=candidate.condition.revision.sequence;result.revision_sha256=candidate.sha256;
    result.message=RecalibrationConfirmedText(result.sequence,kind);
    result.log_lines.push_back("recalibration_confirmed=1 sequence="+std::to_string(result.sequence)+" unverified="+(result.unverified?"1":"0")+
        " acknowledged="+(options.acknowledge_unverified?"1":"0")+" revision_sha256="+result.revision_sha256);

    // (6) The record of the confirmation is kept beside the job's record (the condition's format has no place for it). Its failure does not
    // undo the confirmation: the log says so.
    try{
        std::ostringstream s;
        s<<"{\"schema\":\"a0.pair-recalibration-confirmation.v1\",\"pairId\":"<<Esc(outcome.pair_id)<<",\"referenceCamera\":"<<Esc(m2e::AliasAt(candidate_placement,m2e::RigSide::left))<<",\"targetCamera\":"<<Esc(m2e::AliasAt(candidate_placement,m2e::RigSide::right))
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
        (void)sink.WriteConfirmationRecord(Bytes(s.str()));
    }catch(const std::exception&){result.log_lines.push_back("recalibration_confirmation_record_written=0");}
    return result;
}
}
