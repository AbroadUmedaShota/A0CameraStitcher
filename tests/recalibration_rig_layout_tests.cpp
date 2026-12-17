// The calibration with the cameras placed another way (#463; recalibration_job_core.hpp): the placement checks that stop the job before it
// makes anything, the path of one pair that never writes for a changed placement, the start from the provisional condition on the path of the
// mat, and the record of the placement. The computation is not run: the checks come before any original is read, and the job that is let
// through stops at `mat-grid-unavailable` (no measurement is given), so the whole file runs in seconds. Camera and window free; the settings
// are temporary folders. Argument 1 is the shared rig profile v2 fixture folder.
// Every size, count and text below is a value of this test; the rig is synthetic.
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/common/protocol_json.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace m2e=a0::m2::experimental;
namespace ps=a0::phase0::experimental::pair_synthetic;
namespace json=a0::common::protocol_json;
namespace fs=std::filesystem;

namespace {
int checks=0,failures=0;
void Check(bool value,const char* what,int line){++checks;if(!value){++failures;std::cerr<<"FAILED (line "<<line<<"): "<<what<<'\n';}}
#define CHECK(expr) Check((expr),#expr,__LINE__)
bool Has(const std::string& text,const std::string& part){return text.find(part)!=std::string::npos;}
bool HasLine(const std::vector<std::string>& lines,const std::string& part){
    for(const auto& l:lines)if(Has(l,part))return true;
    return false;
}
bool HasCode(const RecalibrationJobOutcome& o,const std::string& code){
    for(const auto& f:o.findings)if(f.code==code)return true;
    return false;
}

const m2e::FixedCompositeSha256 kHash=ps::Hash();
const auto kNow=std::chrono::system_clock::time_point{std::chrono::sys_days{std::chrono::year{2000}/1/1}+std::chrono::hours(12)};
constexpr const char* kMeasuredAt="2000-01-01T00:00:00Z";

std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
// Every file of a folder, by relative name, with its bytes: two snapshots are equal when nothing was added, removed or changed.
std::map<std::string,std::string> Snapshot(const fs::path& folder){
    std::map<std::string,std::string> files;
    if(!fs::exists(folder))return files;
    for(const auto& entry:fs::recursive_directory_iterator(folder))
        if(entry.is_regular_file())files[fs::relative(entry.path(),folder).generic_string()]=ReadAll(entry.path());
    return files;
}
fs::path TempParent(){
    char* value=nullptr;size_t length=0;
    if(_dupenv_s(&value,&length,"A0_TEST_TMPDIR")==0 && value!=nullptr){
        const std::string text(value);std::free(value);
        if(!text.empty())return fs::path(text);
    }
    return fs::temp_directory_path();
}
fs::path root;

struct JsonFailure {[[noreturn]] static void Fail(std::string_view,std::string_view){throw std::invalid_argument("test json");}};
json::JsonValue Tree(const std::string& text){return json::BasicJsonParser<JsonFailure>(text).Parse();}

std::string fixture;

// A job's record, kept in memory; every question put to the sink is counted.
struct MemorySink final : RecalibrationRecordSink {
    int created=0;
    bool staging_taken=false;
    std::map<std::string,std::string> records;
    std::vector<std::string> log;
    bool CreateStaging() override{++created;return !staging_taken;}
    void WriteRecord(std::string_view name,const std::vector<std::uint8_t>& bytes) override{records[std::string(name)]=std::string(bytes.begin(),bytes.end());}
    std::optional<RecalibrationSampleOriginals> SampleOriginals(const fs::path&,const fs::path&) override{return std::nullopt;}
    fs::path SampleReviewFolder() override{return root/"never-asked";}
    void Log(std::string line) override{log.push_back(std::move(line));}
};

// A settings folder with the synthetic rig and revision r000001 in today's placement (A on the left, both cameras unturned).
struct SynthSettings {fs::path folder;m2e::LoadedFixedCompositeConditionV3 loaded;std::string profile;};
SynthSettings MakeSettings(const std::string& name){
    const auto folder=root/name;
    const auto profile=ps::ProfileText(fixture,false);
    auto made=ps::MakeSettings(folder,profile,m2e::MountOrientation::normal,ps::TallRaster());
    return SynthSettings{folder,std::move(made.loaded),profile};
}
m2e::RigPlacement PlacedBoth(m2e::RigBody left,int turns){
    return m2e::RigPlacement{m2e::PlacedCamera{left,m2e::QuarterTurns::Check(turns)},m2e::PlacedCamera{m2e::OtherBody(left),m2e::QuarterTurns::Check(turns)}};
}
std::vector<m2e::RigPlacement> AllPlacements(){
    std::vector<m2e::RigPlacement> all;
    for(const auto left:{m2e::RigBody::cam_a,m2e::RigBody::cam_b})
        for(int l=0;l<4;++l)for(int r=0;r<4;++r)
            all.push_back(m2e::RigPlacement{m2e::PlacedCamera{left,m2e::QuarterTurns::Check(l)},m2e::PlacedCamera{m2e::OtherBody(left),m2e::QuarterTurns::Check(r)}});
    return all;
}

int staging_number=0;
// The originals are named but never read: every check of this file stops the job before the first original is opened.
RecalibrationJobRequest Request(const SynthSettings& s,bool mat_pair){
    RecalibrationJobRequest r;
    r.original_a=root/"not-read-a.jpg";r.original_b=root/"not-read-b.jpg";
    r.sha_a=std::string(64,'a');r.sha_b=std::string(64,'b');
    r.pair_id="pair-0042";r.measured_at_utc=kMeasuredAt;
    if(mat_pair){
        RecalibrationMatPair m;
        m.original_a=root/"not-read-mat-a.jpg";m.original_b=root/"not-read-mat-b.jpg";
        m.sha_a=std::string(64,'c');m.sha_b=std::string(64,'d');m.pair_id="pair-0041";m.measured_at_utc=kMeasuredAt;
        r.mat_pair=m;
    }
    r.settings_folder=s.folder;r.staging_folder=root/("staging-"+std::to_string(++staging_number));
    r.hash=kHash;r.live_view_stopped=true;r.thread_count=1;r.now=kNow;
    return r;
}

// ---- The path of one pair never writes for a placement that is not the condition's ----------------------------------------------------
void OnePairPath(const SynthSettings& s){
    const auto before=Snapshot(s.folder);
    const auto n=m2e::PlacementOfCondition(s.loaded.condition);
    CHECK(n==m2e::RigPlacement{});
    for(const auto& layout:AllPlacements()){
        MemorySink sink;
        sink.staging_taken=true;   // a job that passes the placement checks asks for its folder and is told that it is taken: nothing is read or made
        auto request=Request(s,false);
        request.rig_layout=layout;
        const auto o=RunRecalibrationJobCore(request,sink);
        if(layout==n){
            // Today's placement: nothing about the placement is said anywhere, and the job goes on to ask for its record folder.
            CHECK(!HasCode(o,"placement-changed") && !HasCode(o,"placement-unusable") && HasCode(o,"staging-exists"));
            CHECK(!HasLine(sink.log,"rig_left=") && !HasLine(sink.log,"recalibration_rig_layout") && !HasLine(sink.log,"recalibration_provisional"));
            CHECK(sink.created==1 && o.provisional_sha256.empty());
            continue;
        }
        // Every other placement: refused before anything is made, for the path of one pair writes the target's block alone.
        CHECK(HasCode(o,"placement-changed") && !o.candidate && !o.ready && o.verdict==RecalibrationVerdict::unusable);
        CHECK(sink.created==0 && sink.records.empty() && !fs::exists(request.staging_folder));
        CHECK(o.rig_layout && *o.rig_layout==layout && o.provisional_sha256.empty());
        CHECK(HasLine(sink.log,"recalibration_rig_layout "+m2e::RigLayoutLogFields(layout)) && HasLine(sink.log,"condition_layout_differs=1"));
        CHECK(Snapshot(s.folder)==before);
    }
    // No placement in the request is the condition's own.
    {
        MemorySink taken;taken.staging_taken=true;
        const auto o=RunRecalibrationJobCore(Request(s,false),taken);
        CHECK(HasCode(o,"staging-exists") && taken.created==1 && o.rig_layout && *o.rig_layout==n);
        CHECK(!HasLine(taken.log,"rig_left="));
    }
    CHECK(Snapshot(s.folder)==before);
}

// ---- The path of the mat starts from the provisional condition ---------------------------------------------------------------------
void MatPath(const SynthSettings& s){
    const auto before=Snapshot(s.folder);
    const auto n=m2e::PlacementOfCondition(s.loaded.condition);
    const auto b_left=PlacedBoth(m2e::RigBody::cam_b,0);
    // B on the left, both cameras unturned: the one placement that the condition can be carried to. The job makes its record folder and stops at the
    // grid (no measurement was given); nothing is written to the settings.
    {
        MemorySink sink;
        auto request=Request(s,true);
        request.rig_layout=b_left;
        const auto o=RunRecalibrationJobCore(request,sink);
        CHECK(HasCode(o,"mat-grid-unavailable") && !HasCode(o,"placement-changed") && !HasCode(o,"placement-unusable") && !o.candidate);
        CHECK(sink.created==1 && o.rig_layout && *o.rig_layout==b_left);
        // The parent is the revision on disk, and the provisional condition is named by its own hash, never as the parent.
        CHECK(o.parent_sha256==s.loaded.file_sha256 && o.provisional_sha256.size()==64 && o.provisional_sha256!=s.loaded.file_sha256);
        CHECK(HasLine(sink.log,"recalibration_rig_layout rig_left=CAM-B rig_left_turns=0 rig_right=CAM-A rig_right_turns=0 condition_layout_differs=1"));
        CHECK(HasLine(sink.log,"recalibration_provisional_start provisional_sha256="+o.provisional_sha256));
        // The record says which placement the pair was taken in and which provisional condition it started from.
        const auto report=sink.records.find("recalibration-report.json");
        CHECK(report!=sink.records.end());
        if(report!=sink.records.end()){
            const auto text=report->second;
            CHECK(Has(text,"\"rigLayout\":"+m2e::RigPlacementJson(b_left)) && Has(text,"\"provisionalConditionSha256\":\""+o.provisional_sha256+"\""));
            const auto tree=Tree(text);
            CHECK(tree.object.count("rigLayout")==1 && tree.object.at("rigLayout").object.at("left").object.at("camera").string=="CAM-B");
        }
        CHECK(Snapshot(s.folder)==before && !fs::exists(request.staging_folder));
    }
    // Today's placement on the path of the mat: the same stop, and no word of the layout anywhere (the bytes of the record and the log stay as they were).
    {
        MemorySink sink;
        auto request=Request(s,true);
        const auto o=RunRecalibrationJobCore(request,sink);
        CHECK(HasCode(o,"mat-grid-unavailable") && sink.created==1 && o.rig_layout && *o.rig_layout==n && o.provisional_sha256.empty());
        CHECK(!HasLine(sink.log,"rig_left=") && !HasLine(sink.log,"recalibration_provisional"));
        const auto report=sink.records.find("recalibration-report.json");
        CHECK(report!=sink.records.end() && (report==sink.records.end() || (!Has(report->second,"rigLayout") && !Has(report->second,"provisionalConditionSha256"))));
    }
    // The grid and the pair with the drawing are read in one placement.
    {
        MemorySink sink;
        auto request=Request(s,true);
        request.rig_layout=b_left;request.rig_layout_at_mat=n;
        const auto o=RunRecalibrationJobCore(request,sink);
        CHECK(HasCode(o,"placement-changed") && sink.created==0 && sink.records.empty() && !o.candidate);
        MemorySink same;
        auto agreeing=Request(s,true);
        agreeing.rig_layout=b_left;agreeing.rig_layout_at_mat=b_left;
        CHECK(HasCode(RunRecalibrationJobCore(agreeing,same),"mat-grid-unavailable") && same.created==1);
    }
    // Of the 32 placements, the one of the condition and the swap with the same turns go on; every other is refused as unusable before the record
    // folder is made (stage 1 carries no change of a camera's turn), and nothing is written.
    int went_on=0,refused=0;
    for(const auto& layout:AllPlacements()){
        MemorySink sink;
        auto request=Request(s,true);
        request.rig_layout=layout;
        const auto o=RunRecalibrationJobCore(request,sink);
        if(layout==n || layout==b_left){
            ++went_on;
            CHECK(HasCode(o,"mat-grid-unavailable") && sink.created==1);
        }else{
            ++refused;
            CHECK(HasCode(o,"placement-unusable") && !o.candidate && !o.ready && sink.created==0 && sink.records.empty() && o.provisional_sha256.empty());
            CHECK(HasLine(sink.log,"recalibration_provisional_refused reason=") && !fs::exists(request.staging_folder));
            for(const auto& f:o.findings)if(f.code=="placement-unusable")CHECK(f.reason=="turn-not-supported");
        }
    }
    CHECK(went_on==2 && refused==30);
    CHECK(Snapshot(s.folder)==before);
}

// ---- What is refused as a programming error ------------------------------------------------------------------------------------------
void Errors(const SynthSettings& s){
    const m2e::RigPlacement twice{m2e::PlacedCamera{m2e::RigBody::cam_a,m2e::QuarterTurns{}},m2e::PlacedCamera{m2e::RigBody::cam_a,m2e::QuarterTurns{}}};
    for(const bool at_mat:{false,true}){
        MemorySink sink;
        auto request=Request(s,true);
        if(at_mat)request.rig_layout_at_mat=twice;else request.rig_layout=twice;
        bool threw=false;
        try{(void)RunRecalibrationJobCore(request,sink);}catch(const std::invalid_argument&){threw=true;}
        CHECK(threw && sink.created==0 && sink.records.empty());
    }
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the shared rig profile v2 fixture folder");
        fixture=ReadAll(fs::path(argv[1])/"calibrated-draft.json");
        if(fixture.empty())throw std::runtime_error("the fixture profile is missing");
        root=TempParent()/("a0-recal-rig-layout-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(root);
        const auto settings=MakeSettings("settings");
        OnePairPath(settings);
        MatPath(settings);
        Errors(settings);
        std::error_code ignored;fs::remove_all(root,ignored);
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
