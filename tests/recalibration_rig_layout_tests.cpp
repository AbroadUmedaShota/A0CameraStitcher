// The calibration with the cameras placed another way (#463; recalibration_job_core.hpp): the placement checks that stop the job before it
// makes anything, the path of one pair that never writes for a changed placement, the start from the provisional condition on the path of the
// mat, and the record of the placement. Most checks do not run the computation: they come before any original is read, and the job that is let
// through stops at `mat-grid-unavailable` (no measurement is given). Camera and window free; the settings are temporary folders. Argument 1 is
// the shared rig profile v2 fixture folder.
//
// Stage 2 (quarter turns) adds two groups:
//   R1  the path of the mat after a quarter turn (kTwelvePlacements [2], [3], [8]): the job starts from the provisional condition made from
//       revision 1 in today's placement, the grid of each body is read with the provisional camera of that body, and the candidate is a
//       revision v4 of the new placement whose parent is revision 1's file. The mat photographs are drawn at full size by the grid sheet test
//       scene (tests/grid_sheet_scene.hpp) as the provisional camera of each body sees a square grid, the camera nudged by a fraction of a
//       degree; the grid is read by the real reading of the recalibration (ReadMatGrid, library a0_recalibration_grid_reading, which this test
//       target is allowed to link), so a turned picture in its stored order is read as the product reads it. The proposal from the readings is
//       still a stand-in. A blank mat is refused without a throw with the reading's own refusal code, and the refusal's log line names the
//       placement.
//   T-A7 the wide start per side: stage 1's formulas (copied below) against the per-side ones for counts 0 and 2, bit for bit, and the wide
//       start itself on a drawn document for today's placement, both cameras turned 180 degrees, [2] and [8]: no throw, and either matched
//       points or the reason.
//   H-3  bodies turned by an odd and an even count (the two upright pictures differ in shape): the windows of CommonShapeWindowsOf as a pure
//       function, the wide start on the four such placements (it finds the overlap, with a pose near zero), and the whole path of the mat
//       with the product's reading and the product's proposal for A 0 / B 1 and A 1 / B 0.
// Every size, count and text below is a value of this test; the rig is synthetic.
#include "a0/phase0/experimental/recalibration_job_core.hpp"
#include "a0/phase0/experimental/recalibration_job.hpp"
#include "a0/common/protocol_json.hpp"
#include "a0/m2/document_render.hpp"
#include "a0/m2/experimental/fixed_composite_condition_v3.hpp"
#include "a0/m2/experimental/fixed_composite_creation_v3.hpp"
#include "a0/m2/experimental/fixed_composite_profile_common.hpp"
#include "a0/m2/experimental/fixed_composite_recalibration.hpp"
#include "a0/m2/experimental/fixed_composite_selection.hpp"
#include "a0/m2/experimental/parallax_correction.hpp"
#include "a0/m2/optical_planner.hpp"
#include "a0/m2/experimental/quarter_turn.hpp"
#include "a0/m2/experimental/recalibration_grid_reading.hpp"
#include "a0/m2/experimental/rig_placement.hpp"
#include "a0/m2/experimental/still_review.hpp"
#include "a0/m2/rig_profile_v2.hpp"
#include "a0/phase0/experimental/pair_review_synthetic.hpp"
#include "a0/phase0/experimental/fixed_composite_preview.hpp"
#include "grid_sheet_scene.hpp"
#include "rig_turn_cases.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace a0::phase0::experimental;
namespace m2e=a0::m2::experimental;
namespace rc=a0::m2::experimental::recalibration;
namespace cr=a0::m2::experimental::content_registration;
namespace render=a0::m2::render;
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
constexpr const char* kRecord="{\"schema\":\"test-record\"}";

std::string ReadAll(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
std::vector<unsigned char> Bytes(const std::string& text){return std::vector<unsigned char>(text.begin(),text.end());}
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
fs::path NewFolder(const std::string& name){const auto path=root/name;fs::create_directories(path);return path;}

struct JsonFailure {[[noreturn]] static void Fail(std::string_view,std::string_view){throw std::invalid_argument("test json");}};
json::JsonValue Tree(const std::string& text){return json::BasicJsonParser<JsonFailure>(text).Parse();}
const json::JsonValue& At(const json::JsonValue& v,const char* key){return v.object.at(key);}
render::Matrix3 MatrixOfProfile(const json::JsonValue& profile,const std::string& alias){
    const auto& rows=At(At(At(At(profile,"cameras"),alias.c_str()),"projection"),"documentToImage").array;
    render::Matrix3 m{};
    for(size_t r=0;r<3;++r)for(size_t c=0;c<3;++c)m[r*3+c]=std::stod(rows[r].array[c].string);
    return m;
}
bool SameMatrix(const render::Matrix3& a,const render::Matrix3& b,double tolerance){
    for(std::size_t i=0;i<9;++i)if(!(std::abs(a[i]-b[i])<=tolerance*std::max(1.0,std::abs(b[i]))))return false;
    return true;
}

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

int staging_number=0;
// The originals are named but never read: every check that uses this request stops the job before the first original is opened.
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
    // Of the 32 placements, every one is tried (stage 2 carries a change of a camera's turn): a placement that the condition can be carried to goes on to
    // the grid; one whose provisional condition cannot be made (the two pictures would not overlap or cover the raster, as the physical geometry of this
    // synthetic rig says; how many that is depends on the rig and is not fixed here) is refused as unusable with the provisional condition's own reason,
    // before the record folder is made. None throws, none is refused as a turn that is not carried, and nothing is written to the settings. The 16
    // placements whose bodies are turned one by an odd and one by an even count (#464 H-3) go through the same rule as the other 16: none is refused
    // by name before the provisional condition is made, so no line of a refusal of the placement as such is ever logged.
    int went_on=0,refused=0,mixed_went_on=0;
    for(const auto& layout:AllPlacements()){
        MemorySink sink;
        auto request=Request(s,true);
        request.rig_layout=layout;
        // This loop holds the refusal of the carried cameras itself: the provisional condition is not made again from the drawing here (the next
        // block says what the job does when it is).
        request.computation.provisional_from_drawing=nullptr;
        std::optional<RecalibrationJobOutcome> o;
        try{o=RunRecalibrationJobCore(request,sink);}
        catch(const std::exception& error){std::cerr<<"  the job threw for "<<m2e::RigLayoutLogFields(layout)<<": "<<error.what()<<'\n';}
        CHECK(o.has_value());
        if(!o)continue;
        CHECK(!HasLine(sink.log,"recalibration_placement_refused"));
        if(HasCode(*o,"mat-grid-unavailable")){
            ++went_on;
            if(layout.left.turns.Odd()!=layout.right.turns.Odd())++mixed_went_on;
            CHECK(sink.created==1 && !HasCode(*o,"placement-unusable"));
            CHECK(layout==n || (o->provisional_sha256.size()==64 && HasLine(sink.log,"recalibration_provisional_start provisional_sha256=")));
        }else{
            ++refused;
            CHECK(layout!=n && layout!=b_left);
            CHECK(HasCode(*o,"placement-unusable") && !o->candidate && !o->ready && sink.created==0 && sink.records.empty() && o->provisional_sha256.empty());
            CHECK(!fs::exists(request.staging_folder));
            CHECK(HasLine(sink.log,"recalibration_provisional_refused reason="));
            for(const auto& f:o->findings)
                if(f.code=="placement-unusable")
                    CHECK(f.reason=="uncovered" || f.reason=="invalid");
            // With the product's own re-making and a drawing pair that cannot be read: the refusal of the carried cameras is logged as before, the
            // drawing pair is read before anything is made (nothing is, and nothing is written), and its failure is the finding.
            MemorySink again;
            auto remade=Request(s,true);
            remade.rig_layout=layout;
            const auto r=RunRecalibrationJobCore(remade,again);
            CHECK(HasCode(r,"decode-failed") && !HasCode(r,"placement-unusable") && !r.candidate && again.created==0 && again.records.empty());
            CHECK(HasLine(again.log,"recalibration_provisional_refused reason=") && !HasLine(again.log,"recalibration_provisional_from_drawing"));
            CHECK(!r.provisional_from_drawing && r.provisional_sha256.empty() && !fs::exists(remade.staging_folder));
        }
    }
    std::cout<<"the 32 placements on the side-by-side rig: "<<went_on<<" went on to the grid ("<<mixed_went_on<<" of them with bodies turned one odd and one even), "
        <<refused<<" refused as unusable by the provisional condition\n";
    CHECK(went_on+refused==32 && went_on>=2);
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

// ==== R1: the path of the mat after a quarter turn =======================================================================================
// A rig whose two cameras look at the raster near their principal points, so that a camera turned a quarter about its optical axis still sees
// the whole raster: A's principal point is at X = 620 mm, B's at X = 680 mm, both at Y = 240 mm (10 pixels per mm, no distortion). Revision 1
// is in today's placement (A on the left, both unturned).
std::string TurnRigText(){
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(fixture,0,{10,0,-2520.5,0,10,55.5}),1,{10,0,-3120.5,0,10,55.5});
}
// 180 mm x 160 mm at 254 DPI (1800 x 1600 pixels); the seam column 900 is X = 650 mm.
render::OutputRaster TurnRigRaster(){return ps::Raster(560000,100000,740000,260000,254);}
// `check_line_px` sets the line of the check of a new profile (the estimator's own agreement); without it the folder is ps::MakeSettings' own.
ps::Settings MakeSettingsOfRig(const std::string& name,const std::string& profile,const render::OutputRaster& raster,std::optional<double> check_line_px){
    if(!check_line_px)return ps::MakeSettings(root/name,profile,m2e::MountOrientation::normal,raster);
    const auto folder=root/name;
    auto c=ps::SampleCondition(folder,profile,m2e::MountOrientation::normal,raster);
    c.registration.limits.convergence_px=*check_line_px;
    const auto revisions=folder/std::string(m2e::kFixedCompositeRevisionFolderName);
    fs::create_directories(revisions);
    m2e::WriteFixedCompositeConditionV3(revisions,c);
    auto loaded=m2e::LoadActiveFixedCompositeRevisionV3(revisions,kHash);
    if(!loaded)throw std::runtime_error("the written revision did not come back");
    return {folder,std::move(*loaded),profile};
}
ps::Settings MakeTurnRigSettings(const std::string& name,std::optional<double> check_line_px=std::nullopt){
    return MakeSettingsOfRig(name,TurnRigText(),TurnRigRaster(),check_line_px);
}

// The provisional condition that the job makes for `layout` from the revision in force (the same inputs as the job's: its default raster and seam).
m2e::ProvisionalCondition ProvisionalOf(const ps::Settings& s,const m2e::RigPlacement& layout){
    const RecalibrationJobRequest defaults;
    const auto made=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    if(!made.condition)throw std::runtime_error("the provisional condition was refused: "+std::string(m2e::ProvisionalRefusalCode(*made.refusal))+" "+made.detail);
    return *made.condition;
}
// Its cameras in alias order ([0] CAM-A, [1] CAM-B).
std::array<render::CameraProjection,2> CamerasByAlias(const m2e::ProvisionalCondition& p,const m2e::RigPlacement& layout){
    const auto binding=m2e::BindFixedCompositeProfileV3(p.loaded->condition,p.profile_bytes,kHash);
    const std::array<render::CameraProjection,2> slots{binding.parameters.camera_a,binding.parameters.camera_b};
    return m2e::ToRegistered(layout,slots);
}

// The mat: a square grid of 10 mm lying on the table (the grid sheet test scene's default pitch, 100 pixels in this rig, turned 20 degrees on the
// table), drawn at the full picture size as the camera of a body sees it. The camera is the provisional one turned about its own centre by
// 0.4 and -0.3 degrees: the cameras were not put back exactly where the provisional condition says, and the sheet is not seen exactly square on.
constexpr std::uint8_t kMatBackground=120;
constexpr int kPairGrey[2]{90,170};
// The pose of a camera from its projection: K^-1 H = s [r1 r2 t] for a camera without skew, with r3 = r1 x r2 (the test scene's frames: x right,
// y down, z into the table). Exact for the fixture's cameras and their quarter turns (fx = fy, so a turn about the principal point is a rotation).
grid_scene::Pose PoseOfCamera(const render::CameraProjection& camera){
    const auto& k=camera.intrinsics;const auto& h=camera.document_to_image;
    const auto column=[&](int j){return grid_scene::Vec3{(h[j]-k.cx_pixels*h[6+j])/k.fx_pixels,(h[3+j]-k.cy_pixels*h[6+j])/k.fy_pixels,h[6+j]};};
    const auto c0=column(0),c1=column(1),c2=column(2);
    const double s=std::sqrt(c0[0]*c0[0]+c0[1]*c0[1]+c0[2]*c0[2]);
    const grid_scene::Vec3 r1{c0[0]/s,c0[1]/s,c0[2]/s},r2{c1[0]/s,c1[1]/s,c1[2]/s};
    const grid_scene::Vec3 r3{r1[1]*r2[2]-r1[2]*r2[1],r1[2]*r2[0]-r1[0]*r2[2],r1[0]*r2[1]-r1[1]*r2[0]};
    grid_scene::Pose pose;
    pose.R={r1[0],r2[0],r3[0],r1[1],r2[1],r3[1],r1[2],r2[2],r3[2]};
    pose.T={c2[0]/s,c2[1]/s,c2[2]/s};
    return pose;
}
// The test scene's camera with the camera's own lens, at the full picture size.
grid_scene::Rig RigOfCamera(const render::CameraProjection& camera){
    grid_scene::Rig rig;
    rig.width=ps::kWidth;rig.height=ps::kHeight;
    rig.f=camera.intrinsics.fx_pixels;rig.cx=camera.intrinsics.cx_pixels;rig.cy=camera.intrinsics.cy_pixels;
    rig.lens=camera.distortion;
    return rig;
}
// The pose that the mat is drawn with: the camera's own pose nudged by 0.4 and -0.3 degrees (times `scale`: 0 is the camera's own pose).
// `about` turns the axes of the nudge by that many quarters about the optical axis: the tilt that a body turned by quarters has against the
// document, given to a body that is not turned.
grid_scene::Pose NudgedPoseOf(const render::CameraProjection& camera,double scale=1.0,int about=0){
    const auto pose=PoseOfCamera(camera);
    const auto tilt=grid_scene::Mul(grid_scene::RotX(0.4*scale*grid_scene::kDeg),grid_scene::RotY(-0.3*scale*grid_scene::kDeg));
    const auto nudge=grid_scene::Mul(grid_scene::RotZ(90.0*about*grid_scene::kDeg),grid_scene::Mul(tilt,grid_scene::RotZ(-90.0*about*grid_scene::kDeg)));
    grid_scene::Pose nudged;
    nudged.R=grid_scene::Mul(nudge,pose.R);
    nudged.T=grid_scene::Apply(nudge,pose.T);
    return nudged;
}
render::BgrImage DrawMat(const render::CameraProjection& camera,double scale=1.0,int about=0){
    grid_scene::Scene scene;
    scene.rig=RigOfCamera(camera);
    scene.pose=NudgedPoseOf(camera,scale,about);
    scene.mat_deg=20;
    return grid_scene::Renderer(scene).Render();
}
// The camera of the mat photograph as a projection: what DrawMat draws is what this camera sees. The pair with the drawing is drawn through it
// (DrawDocument), so that both photographs of one camera show the same geometry, as the camera that was moved by a fraction of a degree would.
render::CameraProjection NudgedCamera(const render::CameraProjection& camera,double scale=1.0,int about=0){
    return grid_scene::ProjectionOf(RigOfCamera(camera),NudgedPoseOf(camera,scale,about));
}

// What the reading and the stand-in of the proposal saw.
struct TurnSeen {
    std::vector<std::string> aliases;
    std::vector<render::Matrix3> matrices;      // the projection the grid of each photograph was read with, in the order asked
    std::array<std::string,2> refusal;          // the reading's refusal code, by body (empty: measured)
    int proposed=0;
    int from_drawing=0;                         // how many times the provisional condition was made again from the pair with the drawing
    std::string active_sha;
};
// The candidate that the mat path would make, from the same public pieces the real one calls (as the stage 1 test of the swap builds it): the
// matrices are the provisional condition's, in slots, the left one 20 pixels further along its image's x.
rc::Proposal ProposeTurned(const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha){
    const auto placement=m2e::PlacementOfCondition(in.active);
    const auto parent_profile=Tree(in.profile_bytes);
    std::array<render::Matrix3,2> matrices{MatrixOfProfile(parent_profile,std::string(m2e::AliasAt(placement,m2e::RigSide::left))),
        MatrixOfProfile(parent_profile,std::string(m2e::AliasAt(placement,m2e::RigSide::right)))};
    matrices[0][2]+=20;
    rc::MatProvenance provenance;
    provenance.provenance_id="pair-mat-0123456789abcdef";provenance.measured_at_utc=in.measured_at_utc;
    provenance.input_sha256=mat_sha;provenance.fit={readings[0].fit,readings[1].fit};
    const auto profile=rc::MatProfileText(in.profile_bytes,matrices,provenance,placement);
    const std::string record_sha=in.hash(Bytes(kRecord));
    m2e::FixedCompositeV3Request request;
    request.profile_file=m2e::FixedCompositeProfileFileName(in.hash(Bytes(profile)));request.profile_bytes=profile;
    request.policy_sha256=in.active.source.policy_sha256;
    request.sequence=in.active.revision.sequence+1;request.parent_sha256=in.active_sha256;
    request.change.kind=m2e::FixedCompositeRevisionKind::recalibrated;request.change.report_sha256=record_sha;request.change.pair_id=in.pair_id;
    request.orientation=in.active.orientation;request.placement=in.active.placement;request.raster=in.active.raster;
    request.seam_column=in.active.seam.column;request.seam_origin=m2e::FixedSeamOrigin::operator_set;
    request.registration=in.active.registration;request.seam_gate=in.active.seam_gate;request.revision_rules=in.active.revision_rules;
    const auto condition=m2e::MakeFixedCompositeConditionV3(request,in.now,in.hash,[](const m2e::FixedCompositeConditionV3&,const m2e::FixedCompositeProfileBinding&){});
    auto text=m2e::FormatFixedCompositeConditionV3(condition)+"\n";
    auto sha=in.hash(Bytes(text));
    auto binding=m2e::BindFixedCompositeProfileV3(condition,profile,in.hash);
    rc::Proposal p;
    p.candidate=rc::Candidate{profile,request.profile_file,condition,std::move(text),std::move(sha),std::move(binding),m2e::CreationCheckDetailsV3{}};
    p.wide_performed=true;p.wide.determined=true;p.wide.tiles_agreed=21;p.wide.correspondences=14;
    p.wide.pose=cr::PoseParameters{0,0,0.8,30.0,-1.7,0};p.wide.residual_rms_mm=1.25;p.wide.residual_max_mm=3.5;
    p.fine_raster=in.active.raster;
    p.estimate.state=cr::RegistrationState::verified;p.estimate.has_estimate=true;
    p.estimate_record_text=kRecord;p.estimate_record_sha256=record_sha;
    p.verification.performed=true;p.verification.limit_px=in.active.registration.limits.convergence_px;
    p.verification.state=cr::RegistrationState::verified;p.verification.passed=true;
    p.mat=rc::MatReport{};
    rc::PaperShift shift;shift.state=rc::PaperShiftState::measured;
    p.mat->paper_shift=shift;
    p.ready=true;
    return p;
}
// The grid is read by the recalibration's own reading (the product's measure_grid), with the projection the job gives it; the test only notes
// what was asked and what came back.
RecalibrationComputation RealGridComputation(TurnSeen& seen){
    RecalibrationComputation c;
    c.measure_grid=[&seen](const render::BgrImage& picture,std::string_view alias,const render::CameraProjection& projection){
        const std::size_t body=alias=="CAM-A"?0:1;
        seen.aliases.emplace_back(alias);
        seen.matrices.push_back(projection.document_to_image);
        auto reading=rc::ReadMatGrid(picture,alias,projection);
        seen.refusal[body]=reading.refusal;
        return reading;
    };
    // The product's own re-making of the provisional condition from the drawing, counted: only the job's refusal of the carried cameras may call it.
    c.provisional_from_drawing=[&seen](const m2e::LoadedFixedCompositeConditionV3& in_force,std::string_view profile_bytes,const m2e::RigPlacement& placement,
        const render::BgrImage& left,const render::BgrImage& right,rc::RasterPlacement raster,rc::SeamPlacement seam,const m2e::FixedCompositeSha256& hash){
        ++seen.from_drawing;
        return m2e::MakeProvisionalConditionFromDrawing(in_force,profile_bytes,placement,left,right,raster,seam,hash);
    };
    return c;
}
RecalibrationComputation TurnStandIn(TurnSeen& seen){
    auto c=RealGridComputation(seen);
    c.propose_from_mat=[&seen](const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha,std::int64_t){
        ++seen.proposed;
        seen.active_sha=in.active_sha256;
        return ProposeTurned(in,readings,mat_sha);
    };
    // The stand-in never makes the provisional condition again: a call is counted and is an error (the scenes that use it all have a provisional condition).
    c.provisional_from_drawing=[&seen](const m2e::LoadedFixedCompositeConditionV3&,std::string_view,const m2e::RigPlacement&,const render::BgrImage&,
        const render::BgrImage&,rc::RasterPlacement,rc::SeamPlacement,const m2e::FixedCompositeSha256&)->m2e::ProvisionalFromDrawing{
        ++seen.from_drawing;
        throw std::logic_error("the provisional condition was made again from the drawing in a scene that has one");
    };
    return c;
}
RecalibrationJobRequest TurnRequest(const ps::Settings& s,const std::string& tag,const ps::Frames& pair,const ps::Frames& mat,
    const std::optional<m2e::RigPlacement>& layout,TurnSeen& seen){
    RecalibrationJobRequest request;
    request.original_a=pair.a;request.original_b=pair.b;request.pair_id="pair-0042";request.measured_at_utc=kMeasuredAt;
    RecalibrationMatPair mat_pair;
    mat_pair.original_a=mat.a;mat_pair.original_b=mat.b;mat_pair.pair_id="pair-0007";mat_pair.measured_at_utc="2000-01-01T00:00:05Z";
    request.mat_pair=mat_pair;
    request.rig_layout=layout;
    request.settings_folder=s.folder;request.staging_folder=root/("turn-staging-"+tag);
    request.hash=kHash;request.live_view_stopped=true;request.thread_count=2;request.now=kNow;
    request.computation=TurnStandIn(seen);
    return request;
}

// What a candidate of the mat path says for the placement `layout`, whichever proposal made it (the stand-in's or the real one): the placement and
// the parent, the v4 text, the profile, the record and the log of the job, and the sample's report.
void CheckTurnedCandidate(const ps::Settings& s,const m2e::RigPlacement& layout,const m2e::ProvisionalCondition& provisional,
    const RecalibrationJobRequest& request,const RecalibrationJobOutcome& o){
    const auto& parent=s.loaded;
    const auto& candidate=*o.candidate;
    const std::string left(m2e::AliasAt(layout,m2e::RigSide::left)),right(m2e::AliasAt(layout,m2e::RigSide::right));
    // 2. The candidate's placement is the new one, written as v4 (none of the three can be said with one MountOrientation).
    CHECK(m2e::PlacementOfCondition(candidate.condition)==layout && candidate.condition.placement==std::optional<m2e::RigPlacement>(layout));
    CHECK(candidate.condition.orientation==m2e::MountOrientation::normal);
    // 3. The parent is revision 1's file, never the provisional condition.
    CHECK(candidate.condition.revision.sequence==2 && candidate.condition.revision.parent_sha256==std::optional<std::string>(parent.file_sha256));
    CHECK(o.parent_sha256==parent.file_sha256);
    CHECK(o.provisional_sha256==provisional.provisional_sha256 && o.provisional_sha256!=parent.file_sha256);
    CHECK(candidate.condition.revision.parent_sha256!=std::optional<std::string>(provisional.provisional_sha256));
    // 4. v4 writes the counts by body, and the roles by the side each body is on.
    const std::string counts="\"mountQuarterTurns\":{\"CAM-A\":"+std::to_string(m2e::TurnsOf(layout,m2e::RigBody::cam_a).Count())+
        ",\"CAM-B\":"+std::to_string(m2e::TurnsOf(layout,m2e::RigBody::cam_b).Count())+"}";
    CHECK(Has(candidate.text,"\"schema\":\"a0.fixed-composite-condition.v4\"") && Has(candidate.text,counts) && !Has(candidate.text,"mountOrientation"));
    CHECK(Has(candidate.text,"\"referenceCamera\":\""+left+"\",\"targetCamera\":\""+right+"\""));
    // The candidate profile carries no count: its order and version follow the body on the left alone (U7).
    {
        const auto profile=Tree(candidate.profile_bytes);
        CHECK(At(At(profile,"documentPlane"),"cameraOrder").string==std::string(m2e::ProfileCameraOrderFor(layout)));
        CHECK(At(profile,"schemaVersion").string==(layout.left.body==m2e::RigBody::cam_b?"2.1.0":"2.0.0"));
        CHECK(!Has(candidate.profile_bytes,"QuarterTurns") && !Has(candidate.profile_bytes,"quarterTurns"));
    }
    // The record of the job and its log name the placement and the provisional condition.
    {
        const auto text=ReadAll(request.staging_folder/"recalibration-report.json");
        CHECK(Has(text,"\"rigLayout\":"+m2e::RigPlacementJson(layout)) && Has(text,"\"provisionalConditionSha256\":\""+o.provisional_sha256+"\""));
        CHECK(At(At(Tree(text),"parent"),"revisionSha256").string==parent.file_sha256);
        CHECK(HasLine(o.log_lines,"recalibration_rig_layout "+m2e::RigLayoutLogFields(layout)+" condition_layout_differs=1"));
        CHECK(HasLine(o.log_lines,"recalibration_provisional_start provisional_sha256="+o.provisional_sha256));
        CHECK(!HasLine(o.log_lines,"recalibration_mat_grid_refused"));
    }
    // The sample is the composite of the candidate, reported with the candidate's placement (v14), not marked provisional.
    {
        const auto review=request.staging_folder/"review"/"uncalibrated-review.json";
        CHECK(fs::exists(review));
        if(fs::exists(review)){
            const auto saved=m2e::LoadSavedStillReview(review);
            CHECK(saved.placement.has_value());
            if(saved.placement)CHECK(saved.placement->placement==layout && !saved.placement->provisional);
            CHECK(Has(ReadAll(review),"\"a0.uncalibrated-still-review.v14\""));
        }
    }
}

void MatPathAfterATurn(const std::string& tag,const m2e::RigPlacement& layout){
    std::cout<<"R1, the mat path after a turn, "<<tag<<": "<<m2e::RigLayoutLogFields(layout)<<"\n";
    const auto s=MakeTurnRigSettings("turn-settings-"+tag);
    const auto& parent=s.loaded;
    CHECK(m2e::PlacementOfCondition(parent.condition)==m2e::RigPlacement{});
    const auto provisional=ProvisionalOf(s,layout);
    const auto cameras=CamerasByAlias(provisional,layout);
    // The provisional camera of each body is revision 1's camera on that side turned about its principal point by the side's count (revision 1 has
    // none; the two lenses of the fixture are the same, so the carried matrix is revision 1's own).
    {
        const auto n_binding=m2e::BindFixedCompositeProfileV3(parent.condition,s.profile,kHash);
        const std::array<render::CameraProjection,2> n_slots{n_binding.parameters.camera_a,n_binding.parameters.camera_b};
        for(std::size_t body=0;body<2;++body){
            const auto side=m2e::SideOf(layout,m2e::RigBodyAtRegisteredIndex(body));
            const auto want=m2e::TurnCameraAboutPrincipalPoint(n_slots[m2e::SlotOf(side)],m2e::TurnsAt(layout,side));
            CHECK(SameMatrix(cameras[body].document_to_image,want.document_to_image,1e-12));
            // The mat is drawn from that camera: the pose taken from its projection gives the projection back (before the nudge).
            CHECK(SameMatrix(grid_scene::ProjectionOf(RigOfCamera(cameras[body]),PoseOfCamera(cameras[body])).document_to_image,cameras[body].document_to_image,1e-9));
        }
    }
    const auto mat=ps::WriteFrames(NewFolder("turn-mat-"+tag),DrawMat(cameras[0]),DrawMat(cameras[1]));
    const auto pair=ps::WriteFrames(NewFolder("turn-pair-"+tag),ps::Flat(static_cast<std::uint8_t>(kPairGrey[0])),ps::Flat(static_cast<std::uint8_t>(kPairGrey[1])));
    TurnSeen seen;
    const auto request=TurnRequest(s,tag,pair,mat,layout,seen);
    const auto before=Snapshot(s.folder);
    const auto o=RunRecalibrationJob(request);
    CHECK(Snapshot(s.folder)==before);   // the job reads the settings and writes nothing there
    CHECK(seen.from_drawing==0 && !o.provisional_from_drawing);   // the carried cameras left a condition: today's path, untouched

    // The grid of each body was read with that body's provisional camera, on the photograph in its stored order, by the real reading, and it was
    // measured: a picture turned a quarter is read as an unturned one is. The tilt it gives is the nudge of the drawing (half a degree), not a
    // reading of something else.
    CHECK(seen.aliases==std::vector<std::string>({"CAM-A","CAM-B"}) && seen.matrices.size()==2);
    if(seen.matrices.size()==2)
        for(std::size_t body=0;body<2;++body){
            CHECK(SameMatrix(seen.matrices[body],cameras[body].document_to_image,0.0));
            if(!seen.refusal[body].empty())std::cerr<<"  the grid of body "<<body<<" was refused: "<<seen.refusal[body]<<'\n';
            CHECK(seen.refusal[body].empty());
        }
    if(o.mat_grid)
        for(std::size_t body=0;body<2;++body)
            if(o.mat_grid->reading[body].measured)CHECK(o.mat_grid->reading[body].tilt_deg>0.1 && o.mat_grid->reading[body].tilt_deg<1.5);
    if(!o.candidate){
        for(const auto& f:o.findings)std::cerr<<"  finding "<<f.code<<" "<<f.reason<<'\n';
        CHECK(o.candidate.has_value());
        return;
    }
    // 1. The path of the mat made a proposal.
    CHECK(seen.proposed==1 && o.mat_grid.has_value() && o.mat_grid && o.mat_grid->reading[0].measured && o.mat_grid->reading[1].measured);
    CHECK(seen.active_sha==parent.file_sha256);
    CheckTurnedCandidate(s,layout,provisional,request,o);
}

// A blank mat after a turn: the job does not throw; it refuses with the reading's own reason, and the refusal's log line (ASCII, one line) names
// the placement. Today's placement gives no such line.
void BlankMatAfterATurn(){
    std::cout<<"R1, a blank mat after a turn\n";
    const auto s=MakeTurnRigSettings("turn-settings-blank");
    const auto mat=ps::WriteFrames(NewFolder("turn-mat-blank"),ps::Flat(kMatBackground),ps::Flat(kMatBackground));
    const auto pair=ps::WriteFrames(NewFolder("turn-pair-blank"),ps::Flat(static_cast<std::uint8_t>(kPairGrey[0])),ps::Flat(static_cast<std::uint8_t>(kPairGrey[1])));
    const auto before=Snapshot(s.folder);
    for(const auto& layout:std::array<std::optional<m2e::RigPlacement>,2>{kTwelvePlacements[2],std::nullopt}){
        const bool turned=layout.has_value();
        TurnSeen seen;
        const auto request=TurnRequest(s,turned?"blank-turned":"blank-today",pair,mat,layout,seen);
        std::optional<RecalibrationJobOutcome> o;
        try{o=RunRecalibrationJob(request);}
        catch(const std::exception& error){std::cerr<<"  the job threw: "<<error.what()<<'\n';}
        CHECK(o.has_value());
        if(!o)continue;
        CHECK(seen.from_drawing==0 && !o->provisional_from_drawing);
        CHECK(!o->candidate && seen.proposed==0 && HasCode(*o,"mat-grid-not-measured"));
        // The refusal is the reading's own code (the grid sheet measurement's), carried unchanged into the finding and the log line.
        CHECK(!seen.refusal[0].empty() && !seen.refusal[1].empty());
        for(const auto& f:o->findings)if(f.code=="mat-grid-not-measured")CHECK(!f.reason.empty() && (f.reason==seen.refusal[0] || f.reason==seen.refusal[1]));
        CHECK(o->facts.mat_grid_refused[0] && o->facts.mat_grid_refused[1]);
        if(turned){
            CHECK(o->provisional_sha256.size()==64);
            const std::string line="recalibration_mat_grid_refused "+m2e::RigLayoutLogFields(*layout)+" camera=a refusal="+seen.refusal[0];
            CHECK(HasLine(o->log_lines,line) && HasLine(o->log_lines,"recalibration_mat_grid_refused "+m2e::RigLayoutLogFields(*layout)+" camera=b refusal="+seen.refusal[1]));
            for(const auto& l:o->log_lines)
                if(Has(l,"recalibration_mat_grid_refused"))
                    CHECK(std::all_of(l.begin(),l.end(),[](char c){return static_cast<unsigned char>(c)>=0x20 && static_cast<unsigned char>(c)<0x7f;}));
        }else{
            CHECK(!HasLine(o->log_lines,"recalibration_mat_grid_refused") && !HasLine(o->log_lines,"rig_left="));
        }
    }
    CHECK(Snapshot(s.folder)==before);
}

// ==== T-A7: the wide start per side ======================================================================================================
std::uint64_t Bits(double v){std::uint64_t b=0;std::memcpy(&b,&v,sizeof b);return b;}
bool SameBits(render::Point a,render::Point b){return Bits(a.x)==Bits(b.x) && Bits(a.y)==Bits(b.y);}
// Stage 1's half turn of a picture, copied: the order of the pixels reversed.
render::BgrImage HalfTurnStage1(const render::BgrImage& image){
    render::BgrImage out{image.width,image.height,std::vector<std::uint8_t>(image.bgr.size())};
    const std::size_t pixels=static_cast<std::size_t>(image.width)*image.height;
    for(std::size_t i=0;i<pixels;++i)
        for(std::size_t c=0;c<3;++c)out.bgr[i*3+c]=image.bgr[(pixels-1-i)*3+c];
    return out;
}
// The three steps of the wide start that the per-side counts changed, against stage 1's expressions (copied): the turn of the two pictures, the
// prior and the tiles carried back to the stored order. With these equal for counts 0 and 2 the function is stage 1's for today's two placements.
void WideStartFormulas(const ps::Settings& s){
    std::cout<<"T-A7, the formulas of the wide start\n";
    // Stage 1 read the turn from the orientation; the per-side counts of the same two conditions say the same.
    CHECK(m2e::SideTurnsOfCondition(s.loaded.condition)==m2e::SideTurns{});
    {
        auto turned=s.loaded.condition;
        turned.orientation=m2e::MountOrientation::rotated_180;
        const auto counts=m2e::SideTurnsOfCondition(turned);
        CHECK(counts.left.Count()==2 && counts.right.Count()==2 && counts.left==counts.right);
    }
    render::BgrImage tiny{7,5,std::vector<std::uint8_t>(7*5*3)};
    for(std::size_t i=0;i<tiny.bgr.size();++i)tiny.bgr[i]=static_cast<std::uint8_t>((i*37+11)%251);
    const auto two=m2e::TurnImage(tiny,m2e::QuarterTurns::Of(2)),stage1=HalfTurnStage1(tiny);
    CHECK(two.width==stage1.width && two.height==stage1.height && two.bgr==stage1.bgr);
    CHECK(m2e::TurnImage(tiny,m2e::QuarterTurns::Of(0)).bgr==tiny.bgr);
    const std::vector<render::Point> differences{{-12.25,3.5},{5.5,-7.25},{3359.4999999999995,1.5},{0.0,-0.0},{-1e-300,2.5e7},{-0.5,0.5}};
    for(const auto& d:differences){
        // Stage 1: dx=-dx; dy=-dy for rotated-180, nothing otherwise.
        const render::Point stage1_turned{-d.x,-d.y};
        CHECK(SameBits(m2e::TurnVector(d,m2e::QuarterTurns::Of(2)),stage1_turned) && SameBits(m2e::TurnVector(d,m2e::QuarterTurns::Of(0)),d));
        CHECK(std::lround(m2e::TurnVector(d,m2e::QuarterTurns::Of(2)).x)==std::lround(-d.x));
    }
    const std::uint32_t width=ps::kWidth,height=ps::kHeight;
    const double w=static_cast<double>(width),h=static_cast<double>(height);
    std::vector<render::Point> tiles=differences;
    tiles.push_back({0,0});tiles.push_back({7359,4911});tiles.push_back({-0.5,-0.5});tiles.push_back({3679.25,2455.75});
    for(const auto& ia:tiles){
        // Stage 1: ia={w-1-ia.x,h-1-ia.y} for rotated-180 (w, h: A's size; B's is the same).
        const render::Point stage1_back{w-1-ia.x,h-1-ia.y};
        CHECK(SameBits(m2e::UnturnPoint(ia,width,height,m2e::QuarterTurns::Of(2)),stage1_back) && SameBits(m2e::UnturnPoint(ia,width,height,m2e::QuarterTurns::Of(0)),ia));
    }
}

// The document as one camera stores it: a texture of half-millimetre cells (the same for every camera), looked up through the inverse of the
// camera's matrix (the turn rig has no distortion, so the matrix alone maps the document to the pixels).
std::uint8_t Texture(double x_mm,double y_mm){
    const auto i=static_cast<std::int64_t>(std::floor(x_mm*2)),j=static_cast<std::int64_t>(std::floor(y_mm*2));
    std::uint64_t k=static_cast<std::uint64_t>(i)*0x9E3779B97F4A7C15ull^static_cast<std::uint64_t>(j)*0xC2B2AE3D27D4EB4Full;
    k^=k>>29;k*=0xBF58476D1CE4E5B9ull;k^=k>>32;
    return static_cast<std::uint8_t>(40+k%176);
}
render::BgrImage DrawDocument(const render::CameraProjection& camera){
    const auto& m=camera.document_to_image;
    // The inverse of the 3 x 3 matrix by its adjugate.
    const std::array<double,9> adj{m[4]*m[8]-m[5]*m[7],m[2]*m[7]-m[1]*m[8],m[1]*m[5]-m[2]*m[4],
                                   m[5]*m[6]-m[3]*m[8],m[0]*m[8]-m[2]*m[6],m[2]*m[3]-m[0]*m[5],
                                   m[3]*m[7]-m[4]*m[6],m[1]*m[6]-m[0]*m[7],m[0]*m[4]-m[1]*m[3]};
    auto image=ps::Flat(0);
    for(std::uint32_t y=0;y<ps::kHeight;++y)
        for(std::uint32_t x=0;x<ps::kWidth;++x){
            const double u=static_cast<double>(x),v=static_cast<double>(y);
            const double wd=adj[6]*u+adj[7]*v+adj[8];
            const std::uint8_t value=Texture((adj[0]*u+adj[1]*v+adj[2])/wd,(adj[3]*u+adj[4]*v+adj[5])/wd);
            const std::size_t at=(static_cast<std::size_t>(y)*ps::kWidth+x)*3;
            image.bgr[at]=image.bgr[at+1]=image.bgr[at+2]=value;
        }
    return image;
}
// The wide start on the turn rig placed as `layout` says (today's placement when empty): the pair is the document drawn through the provisional camera
// of each side, in the stored order, so the true pose is 0. Nothing is nudged.
struct WideRun {
    rc::WideStart wide;
    bool threw=false;
};
WideRun WideStartOf(const ps::Settings& s,const std::optional<m2e::RigPlacement>& layout,const char* tag){
    std::optional<m2e::ProvisionalCondition> provisional;
    if(layout)provisional=ProvisionalOf(s,*layout);
    rc::Inputs in;
    in.active=provisional?provisional->loaded->condition:s.loaded.condition;
    in.profile_bytes=provisional?provisional->profile_bytes:s.profile;
    in.active_sha256=s.loaded.file_sha256;
    const auto binding=m2e::BindFixedCompositeProfileV3(in.active,in.profile_bytes,kHash);
    // The two pictures in slots (the left one first), each drawn with the camera of its side.
    const auto left=DrawDocument(binding.parameters.camera_a),right=DrawDocument(binding.parameters.camera_b);
    in.camera_a=&left;in.camera_b=&right;
    in.pair_id="pair-0042";in.original_a_sha256=std::string(64,'a');in.original_b_sha256=std::string(64,'b');in.measured_at_utc=kMeasuredAt;
    in.hash=kHash;in.thread_count=2;in.now=kNow;in.design=cr::kRegistrationDesignDraft;
    in.layer_two=m2e::LayerTwoStrainDesignV3{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px,m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
    WideRun run;
    try{run.wide=rc::EstimateWideStart(in);}
    catch(const std::exception& error){run.threw=true;std::cerr<<"  the wide start threw for "<<tag<<": "<<error.what()<<'\n';}
    std::cout<<"T-A7, the wide start, "<<tag<<": determined="<<(run.wide.determined?1:0)<<" reason="<<(run.wide.reason.empty()?"-":run.wide.reason)
             <<" tiles_agreed="<<run.wide.tiles_agreed<<" correspondences="<<run.wide.correspondences<<"\n";
    return run;
}
void WideStartPerSide(const ps::Settings& s){
    struct Case {const char* tag;std::optional<m2e::RigPlacement> layout;};
    const std::array<Case,4> cases{{{"today",std::nullopt},{"both-180",kTwelvePlacements[4]},{"twelve-2",kTwelvePlacements[2]},{"twelve-8",kTwelvePlacements[8]}}};
    for(const auto& c:cases){
        const auto run=WideStartOf(s,c.layout,c.tag);
        const auto& wide=run.wide;
        CHECK(!run.threw);
        CHECK(wide.determined?(wide.correspondences>=2 && wide.reason.empty()):!wide.reason.empty());
        // #464 H-3: the wide start must find the overlap for today's placement and for both bodies turned by two; the check above alone
        // would also pass if it gave up with a reason.
        const std::string_view tag=c.tag;
        if(tag=="today" || tag=="both-180")CHECK(wide.determined && wide.reason.empty());
    }
}

// ==== #464 H-3: bodies turned one by an odd and one by an even count =====================================================================
// The two upright pictures then differ in shape, and the overlap estimator matches pictures of one shape only: the wide start cuts two windows of
// one size from them (CommonShapeWindowsOf) and carries the matched points back by the windows' origins.
// The windows as a pure function. The numbers of the turn rig below are worked out by hand from its matrices (10 pixels per millimetre, A's
// principal point at X = 620 mm and B's at X = 680 mm, both at Y = 240 mm, pictures of 7360 x 4912 pixels): with B turned a quarter, B's upright
// picture is 4912 x 7360 with its principal point at (2455.5, 3679.5) and A's at (3679.5, 2455.5), so a document point is at (10 X - 2520.5,
// 10 Y + 55.5) in A and at (10 X - 4344.5, 10 Y + 1279.5) in B, and A = B + (1824, -1224). With A turned a quarter and B not, A is at
// (10 X - 3744.5, 10 Y + 1279.5) and B at (10 X - 3120.5, 10 Y + 55.5), and A = B + (-624, 1224).
void CommonShapeWindowsPure(){
    std::cout<<"H-3, the windows of two pictures of different shapes\n";
    using Size=m2e::QuarterTurnSize;
    const Size landscape{7360,4912},portrait{4912,7360};
    // Pictures of one size: the identity, the prior unchanged (and an overlap that the prior does not hold is refused, as the estimator refuses it).
    {
        const auto w=rc::CommonShapeWindowsOf(landscape,landscape,1800,-20);
        CHECK(w.has_value() && w->width==7360 && w->height==4912 && w->a_x==0 && w->a_y==0 && w->b_x==0 && w->b_y==0 && w->prior_x==1800 && w->prior_y==-20);
        CHECK(!rc::CommonShapeWindowsOf(landscape,landscape,0,0).has_value() && !rc::CommonShapeWindowsOf(landscape,landscape,7360,0).has_value());
        CHECK(!rc::CommonShapeWindowsOf(landscape,landscape,1800,4912).has_value() && !rc::CommonShapeWindowsOf(landscape,landscape,1800,-4912).has_value());
    }
    // The turn rig, A upright and B turned a quarter (A0 / B1): the windows are 4912 x 4912, A's from x = 1312, B's from y = 1224, the prior between them
    // (512, 0). The overlap of the pictures (A's columns from 1824 to 6736) is inside both windows.
    {
        const auto w=rc::CommonShapeWindowsOf(landscape,portrait,1824,-1224);
        CHECK(w.has_value() && w->width==4912 && w->height==4912 && w->a_x==1312 && w->a_y==0 && w->b_x==0 && w->b_y==1224 && w->prior_x==512 && w->prior_y==0);
    }
    // A turned a quarter and B upright (A1 / B0): A's window from y = 1224, B's from x = 1136.
    {
        const auto w=rc::CommonShapeWindowsOf(portrait,landscape,-624,1224);
        CHECK(w.has_value() && w->width==4912 && w->height==4912 && w->a_x==0 && w->a_y==1224 && w->b_x==1136 && w->b_y==0 && w->prior_x==512 && w->prior_y==0);
    }
    // An ordinary pair side by side with the right picture on its side: the right picture starts 960 pixels before A's right edge. A's window is its
    // 4912 rightmost columns, so the whole overlap stays (the lead of 512 is not wanted when the geometry needs more of A).
    {
        const auto w=rc::CommonShapeWindowsOf(landscape,portrait,6400,-1224);
        CHECK(w.has_value() && w->width==4912 && w->a_x==2448 && w->b_x==0 && w->prior_x==3952 && w->a_y==0 && w->b_y==1224 && w->prior_y==0);
        if(w)CHECK(static_cast<int>(w->width)-w->prior_x==960);
    }
    // The right picture lies further left than the left one begins, or the pictures do not meet in height: no window holds the overlap.
    CHECK(!rc::CommonShapeWindowsOf(landscape,portrait,-100,0).has_value());
    CHECK(!rc::CommonShapeWindowsOf(landscape,portrait,7400,0).has_value());
    CHECK(!rc::CommonShapeWindowsOf(landscape,portrait,1824,5000).has_value());
    CHECK(!rc::CommonShapeWindowsOf(landscape,portrait,1824,-7360).has_value());
    // Whatever the prior, a window that is given lies inside both pictures and holds the prior inside it.
    for(const int px:{-300,0,1,511,512,513,1824,3000,6400,7359,7360})
        for(const int py:{-7000,-4912,-4911,-1224,0,1224,4911,4912,7000})
            for(const auto& pair:{std::pair<Size,Size>{landscape,portrait},std::pair<Size,Size>{portrait,landscape}}){
                const auto w=rc::CommonShapeWindowsOf(pair.first,pair.second,px,py);
                if(!w)continue;
                CHECK(w->a_x+w->width<=pair.first.width && w->a_y+w->height<=pair.first.height && w->b_x+w->width<=pair.second.width && w->b_y+w->height<=pair.second.height);
                CHECK(w->prior_x>0 && w->prior_x<static_cast<int>(w->width) && std::abs(w->prior_y)<static_cast<int>(w->height));
                // The window prior is the prior of the pictures seen from the windows' origins.
                CHECK(w->prior_x==px+static_cast<int>(w->b_x)-static_cast<int>(w->a_x) && w->prior_y==py+static_cast<int>(w->b_y)-static_cast<int>(w->a_y));
            }
}

// The wide start for the four placements whose bodies are turned one odd and one even (A0 / B1, A1 / B0, and the two with B on the left): it finds the
// overlap, with no throw, on the real overlap estimator. The document is drawn through the provisional camera of each side, so the true pose is 0 and
// a window origin that was not carried back would show as a pose far from it.
void WideStartMixedShapes(const ps::Settings& s){
    struct Case {const char* tag;m2e::RigPlacement layout;};
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const std::array<Case,4> cases{{{"A0-B1",Placed(A,0,B,1)},{"A1-B0",Placed(A,1,B,0)},{"B0-A1",Placed(B,0,A,1)},{"B1-A0",Placed(B,1,A,0)}}};
    for(const auto& c:cases){
        WideRun run;
        try{run=WideStartOf(s,c.layout,c.tag);}
        catch(const std::exception& error){std::cerr<<"  the provisional condition of "<<c.tag<<" was refused: "<<error.what()<<'\n';CHECK(false);continue;}
        const auto& wide=run.wide;
        CHECK(!run.threw);
        CHECK(wide.determined && wide.reason.empty() && wide.correspondences>=2);
        if(wide.determined){
            // The pose is against the provisional condition's own profile and the pair is drawn through its cameras: it is the identity, to the
            // matching's pixel (10 pixels to the millimetre).
            std::cout<<"  pose tx="<<wide.pose.tx_mm<<" ty="<<wide.pose.ty_mm<<" rz="<<wide.pose.rz_deg<<" residual_max_mm="<<wide.residual_max_mm<<"\n";
            CHECK(std::abs(wide.pose.tx_mm)<1.0 && std::abs(wide.pose.ty_mm)<1.0 && std::abs(wide.pose.rz_deg)<0.2);
        }
    }
}

// The real path of the mat on a turned placement (the product's reading of the grid, the product's proposal; nothing is a stand-in), the first run
// of the whole path on a placement other than today's. The cameras stand where the provisional condition says: the mat is drawn by DrawMat without
// its nudge, and the pair with the drawing is the document drawn through the same cameras. The line of the check of the new profile is 0.5 px here,
// as in the whole path of the mat on rendered pictures (m2_fixed_composite_recalibration_contracts, MatWholePath): on an exact geometry the estimator
// keeps about a tenth of a pixel of its own bias on these textures, which the tests' 0.02 px does not allow. When the path does not make a
// candidate, the findings and the log lines say at which stage it stopped.
constexpr double kWholePathLinePx=0.5;
struct RealMatRun {
    ps::Settings settings;
    std::optional<m2e::ProvisionalCondition> provisional;   // none on today's placement: the job uses the condition as it is
    RecalibrationJobRequest request;
    std::optional<RecalibrationJobOutcome> outcome;
    TurnSeen seen;
    bool settings_untouched=false;
};
// `nudge` is the scale of DrawMat's nudge for both photographs of each body (0: the cameras stand where the condition says), `about` the quarters
// its axes are turned by. `cameras` are the cameras of the two bodies in alias order; without a placement the job runs on today's.
// `adjust` may replace a part of the computation before the job runs (the reading and the proposal are the product's without it).
void RunRealMatPathWith(RealMatRun& run,const std::string& tag,const std::optional<m2e::RigPlacement>& layout,
    const std::array<render::CameraProjection,2>& cameras,double nudge,int about,const std::function<void(RecalibrationJobRequest&)>& adjust={}){
    const auto mat=ps::WriteFrames(NewFolder("real-mat-"+tag),DrawMat(cameras[0],nudge,about),DrawMat(cameras[1],nudge,about));
    const auto pair=ps::WriteFrames(NewFolder("real-pair-"+tag),DrawDocument(NudgedCamera(cameras[0],nudge,about)),DrawDocument(NudgedCamera(cameras[1],nudge,about)));
    run.request=TurnRequest(run.settings,"real-"+tag,pair,mat,layout,run.seen);
    run.request.computation=RealGridComputation(run.seen);   // the reading is the product's; the proposal is the default: ProposeRecalibrationFromMat
    if(adjust)adjust(run.request);
    const auto before=Snapshot(run.settings.folder);
    try{run.outcome=RunRecalibrationJob(run.request);}
    catch(const std::exception& error){std::cerr<<"  the job threw: "<<error.what()<<'\n';}
    run.settings_untouched=Snapshot(run.settings.folder)==before;   // the job reads the settings and writes nothing there
}
void RunRealMatPath(RealMatRun& run,const std::string& tag,const m2e::RigPlacement& layout,double nudge){
    RunRealMatPathWith(run,tag,layout,CamerasByAlias(*run.provisional,layout),nudge,0);
}
// The check of the new profile passed: the job's own line of it says so (a candidate alone could also be one whose check could not be made).
bool CheckPassed(const RecalibrationJobOutcome& o){
    for(const auto& l:o.log_lines)if(l.rfind("recalibration_verification ",0)==0)return l.find(" state=verified passed=1 ")!=std::string::npos;
    return false;
}
void SayRealMatRun(const RealMatRun& run){
    const auto& o=*run.outcome;
    std::cerr<<"  the grids refused: CAM-A '"<<run.seen.refusal[0]<<"' CAM-B '"<<run.seen.refusal[1]<<"'\n";
    for(const auto& f:o.findings)std::cerr<<"  finding "<<f.code<<" "<<f.reason<<'\n';
    if(o.wide)std::cerr<<"  wide start: determined="<<o.wide->determined<<" reason="<<o.wide->reason<<" tiles_agreed="<<o.wide->tiles_agreed
        <<" correspondences="<<o.wide->correspondences<<" tx="<<o.wide->pose.tx_mm<<" ty="<<o.wide->pose.ty_mm<<" rz="<<o.wide->pose.rz_deg<<'\n';
    else std::cerr<<"  the wide start did not run\n";
    for(const auto& l:o.log_lines)std::cerr<<"  log "<<l<<'\n';
}
void CheckRangeAnew(const m2e::FixedCompositeConditionV3& condition,const std::string& profile_bytes,const std::string& what);
bool SameRaster(const render::OutputRaster& a,const render::OutputRaster& b);
void MatPathReal(const std::string& tag,const m2e::RigPlacement& layout){
    std::cout<<"H-3, the real path of the mat on a turned placement, "<<tag<<": "<<m2e::RigLayoutLogFields(layout)<<"\n";
    const auto s=MakeTurnRigSettings("real-settings-"+tag,kWholePathLinePx);
    RealMatRun run{s,ProvisionalOf(s,layout)};
    RunRealMatPath(run,tag,layout,0.0);
    CHECK(run.outcome.has_value());
    if(!run.outcome)return;
    const auto& o=*run.outcome;
    CHECK(run.settings_untouched);
    CHECK(run.seen.from_drawing==0 && !o.provisional_from_drawing);
    CHECK(!HasCode(o,"placement-unusable") && !HasCode(o,"placement-changed") && !HasLine(o.log_lines,"recalibration_placement_refused"));
    CHECK(o.mat_grid.has_value() && o.mat_grid && o.mat_grid->reading[0].measured && o.mat_grid->reading[1].measured);
    CHECK(o.wide.has_value() && o.wide->determined && o.wide->reason.empty() && o.wide->correspondences>=2);
    // The cameras stand where the provisional condition says, so the paper's content puts the right camera where it is: within a pixel of the
    // matching (10 pixels to the millimetre).
    if(o.wide){CHECK(std::abs(o.wide->pose.tx_mm)<1.0 && std::abs(o.wide->pose.ty_mm)<1.0 && std::abs(o.wide->pose.rz_deg)<0.2);}
    if(!o.candidate){
        SayRealMatRun(run);
        CHECK(o.candidate.has_value());
        return;
    }
    if(!CheckPassed(o))SayRealMatRun(run);
    CHECK(CheckPassed(o));
    CheckTurnedCandidate(s,layout,*run.provisional,run.request,o);
    // #470: with a camera turned a quarter the candidate's range is decided anew from the two new matrices, and the job's log says so. With the
    // bodies swapped and nothing turned the range is asked anew as well (the owner, 2026-12-27) and held against the range that follows
    // revision 1's rows: the log says `keeps_rows=1`, and whether the answer is the range decided anew or the following one.
    const auto& n=s.loaded.condition.raster;
    const auto& r=o.candidate->condition.raster;
    const bool anew=rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(s.loaded.condition),run.request.raster,run.request.seam);
    std::cout<<"  candidate raster mm left="<<static_cast<double>(r.region_um.left)/1000.0<<" top="<<static_cast<double>(r.region_um.top)/1000.0
             <<" right="<<static_cast<double>(r.region_um.right)/1000.0<<" bottom="<<static_cast<double>(r.region_um.bottom)/1000.0
             <<" px="<<r.width_pixels<<"x"<<r.height_pixels<<" anew="<<anew<<"\n";
    CHECK(HasLine(o.log_lines,"recalibration_mat_range "));
    CHECK(HasLine(o.log_lines," keeps_rows=1")==!anew);
    if(anew){
        CHECK(HasLine(o.log_lines,"recalibration_mat_range anew=1 fallback=-"));
        CHECK(r.dpi==n.dpi && r.region_um.top<n.region_um.top && r.region_um.bottom>n.region_um.bottom);
        CHECK(SameRaster(r,o.candidate->binding.parameters.raster));
        CheckRangeAnew(o.candidate->condition,o.candidate->profile_bytes,"the candidate of "+tag);
    }else{
        // No camera is turned a quarter, and the range is decided anew all the same (the owner, 2026-12-27): on this rig the two cameras see well
        // above and below revision 1's rows, so the range decided anew answers and reaches past those rows at both ends. It is covered the way the
        // creation check asks.
        CHECK(HasLine(o.log_lines,"recalibration_mat_range anew=1"));
        CHECK(r.dpi==n.dpi && r.region_um.top<n.region_um.top && r.region_um.bottom>n.region_um.bottom);
        CHECK(SameRaster(r,o.candidate->binding.parameters.raster));
        CheckRangeAnew(o.candidate->condition,o.candidate->profile_bytes,"the candidate of "+tag);
    }
}
// Measured only (no value here fails a check): the same path when each camera is turned about its own centre by DrawMat's nudge (0.4 and -0.3
// degrees), so that the cameras do not stand where the provisional condition says. On these pictures (a texture of half-millimetre cells drawn
// through a tilted camera) the check of the new profile reads some tenths of a pixel on every placement, the one whose geometry is today's
// (the bodies swapped, nothing turned) included, and the path does not always make a candidate. What is checked is that it never ends silently:
// it makes a candidate or says a finding, and writes nothing into the settings. One line per placement, with the placement's fields, the state
// and the job's own line of the check (no value of a picture, no path).
// Two of the scenes are gates all the same (`gated`): the bodies swapped with nothing turned, and today's placement itself, whose geometry is
// the one the path has always run on. There the tilted cameras must come out as a candidate whose check passes at the whole path's line.
void SayTiltedRun(const RealMatRun& run,const std::string& fields,bool gated){
    CHECK(run.outcome.has_value());
    if(!run.outcome)return;
    const auto& o=*run.outcome;
    CHECK(run.settings_untouched);
    CHECK(run.seen.from_drawing==0 && !o.provisional_from_drawing);
    CHECK(o.candidate.has_value() || !o.findings.empty());
    std::string check="-";
    for(const auto& l:o.log_lines)if(l.rfind("recalibration_verification ",0)==0)check=l.substr(0,l.find(" outer_iterations="));
    std::cout<<"mat_path_tilted "<<fields<<" gated="<<(gated?1:0)<<" candidate="<<(o.candidate?1:0)<<" finding="<<(o.findings.empty()?"-":o.findings.front().code)
             <<" wide_determined="<<(o.wide && o.wide->determined?1:0)<<" wide_tiles="<<(o.wide?o.wide->tiles_agreed:0)<<" check="<<check<<"\n";
    if(!gated)return;
    if(!(o.candidate && CheckPassed(o)))SayRealMatRun(run);
    CHECK(o.candidate.has_value() && CheckPassed(o));
}
void MatPathRealTiltedMeasured(const std::string& tag,const m2e::RigPlacement& layout,bool gated){
    const auto s=MakeTurnRigSettings("real-tilted-settings-"+tag,kWholePathLinePx);
    RealMatRun run{s,ProvisionalOf(s,layout)};
    RunRealMatPath(run,"tilted-"+tag,layout,1.0);
    SayTiltedRun(run,m2e::RigLayoutLogFields(layout),gated);
}
// Today's placement itself with the same tilt (the control of the scenes above: no provisional condition, the cameras are the condition's own),
// and with the axes of the tilt turned a quarter (measured only: the tilt that a body turned a quarter has against the document, on bodies
// that are not turned, which tells the tilt's direction from the turn).
void MatPathRealTiltedToday(const std::string& tag,int about,bool gated){
    const auto s=MakeTurnRigSettings("real-tilted-settings-"+tag,kWholePathLinePx);
    RealMatRun run{s};
    const auto binding=m2e::BindFixedCompositeProfileV3(s.loaded.condition,s.profile,kHash);
    RunRealMatPathWith(run,"tilted-"+tag,std::nullopt,{binding.parameters.camera_a,binding.parameters.camera_b},1.0,about);
    SayTiltedRun(run,"today tilt_axes_turned="+std::to_string(about),gated);
}

// #464 M-3: the time to make the provisional condition of each of the 32 placements from the revision in force, with the inputs of the
// product's maker (RigLayoutPartsOf of wpd_agent_product_recalibration.hpp: the raster and the seam of the calibration). Measured only: no
// time fails a check. One line per placement with the placement's fields and the milliseconds, and nothing else (no value of a picture, no
// path). The placement of the condition itself is not made by the maker (the product uses the condition as it is): its call is refused, and
// its line still says the time of that call.
void ProvisionalTimes(const SynthSettings& s){
    std::cout<<"#464 M-3, the time to make the provisional condition of each placement\n";
    for(const auto& layout:AllPlacements()){
        const auto start=std::chrono::steady_clock::now();
        try{(void)m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,kRecalibrationRasterPlacement,kRecalibrationSeamPlacement,kHash);}
        catch(const std::exception&){}
        const std::chrono::duration<double,std::milli> took=std::chrono::steady_clock::now()-start;
        std::cout<<"provisional_condition_time "<<m2e::RigLayoutLogFields(layout)<<" ms="<<took.count()<<"\n";
    }
}

// ==== #468: the cameras carried to a placement leave no provisional condition; the pair with the drawing says where they are =================
// A rig of two cameras 620 mm apart, looking at the raster near their principal points: A's at X = 400 mm, B's at X = 1020 mm, both at Y = 240 mm
// (10 pixels per mm, no distortion). With both bodies turned a quarter, A's picture covers X from 154.4 to 645.6 mm and B's carried one from 774.4 to
// 1265.6 mm: a gap, so the carried cameras give no provisional condition. The raster is 1080 mm x 180 mm at 254 DPI (X from 100 to 1180 mm, inside the A0 sheet's 1189 mm). In the scenes below the right
// camera really stands 200 mm further left than the carried one (its cover is 574.4 to 1065.6 mm, an overlap of 71 mm with A's). Every number in
// the checks is worked out by hand from these matrices; none is a measured value.
std::string PortraitRigText(){
    using ps::detail::WithMatrix;
    return WithMatrix(WithMatrix(fixture,0,{10,0,-320.5,0,10,55.5}),1,{10,0,-6520.5,0,10,55.5});
}
render::OutputRaster PortraitRigRaster(){return ps::Raster(100000,150000,1180000,330000,254);}

// The cameras of one placement of the portrait rig, by slot (the left one first): N's cameras carried to the placement, and the cameras as they
// really stand (the right one 200 mm further left: the matrix times [[1,0,200],[0,1,0],[0,0,1]] from the right).
struct DrawingScene {
    m2e::RigPlacement layout;
    std::array<render::CameraProjection,2> carried;
    std::array<render::CameraProjection,2> truth;
};
DrawingScene MakeDrawingScene(const ps::Settings& s,const m2e::RigPlacement& layout,double right_shift_mm=200.0){
    const auto binding=m2e::BindFixedCompositeProfileV3(s.loaded.condition,s.profile,kHash);
    const std::array<render::CameraProjection,2> n_slots{binding.parameters.camera_a,binding.parameters.camera_b};
    const auto carry=[&](std::size_t slot){
        return m2e::TurnCameraAboutPrincipalPoint(n_slots[slot],m2e::TurnsAt(layout,slot==0?m2e::RigSide::left:m2e::RigSide::right));
    };
    const auto left=carry(0),right=carry(1);
    auto h=right.document_to_image;
    h[2]+=right_shift_mm*h[0];h[5]+=right_shift_mm*h[3];h[8]+=right_shift_mm*h[6];
    return DrawingScene{layout,{left,right},{left,render::CameraProjection(right.intrinsics,right.distortion,h)}};
}
render::Point ProjectPoint(const render::Matrix3& m,double x,double y){
    const double w=m[6]*x+m[7]*y+m[8];
    return {(m[0]*x+m[1]*y+m[2])/w,(m[3]*x+m[4]*y+m[5])/w};
}
// The largest distance (in millimetres at 10 pixels to the millimetre) between two cameras' images of the document points `points`.
double CameraGapMm(const render::Matrix3& a,const render::Matrix3& b,const std::vector<render::Point>& points){
    double gap=0;
    for(const auto& p:points){
        const auto pa=ProjectPoint(a,p.x,p.y),pb=ProjectPoint(b,p.x,p.y);
        gap=std::max(gap,std::hypot(pa.x-pb.x,pa.y-pb.y)/10.0);
    }
    return gap;
}
bool SameRaster(const render::OutputRaster& a,const render::OutputRaster& b){
    return a.region_um.left==b.region_um.left && a.region_um.top==b.region_um.top && a.region_um.right==b.region_um.right && a.region_um.bottom==b.region_um.bottom &&
        a.dpi==b.dpi && a.width_pixels==b.width_pixels && a.height_pixels==b.height_pixels;
}
const std::vector<render::Point> kOverlapPoints{{590,200},{610,240},{630,300}};   // inside the real overlap (574.4 to 645.6 mm), inside the raster's rows

// T1a, T1b and T1c: the maker from the drawing on one placement. `expect_trim` says that the left camera does not see the raster's left edge.
void ProvisionalFromTheDrawing(const std::string& tag,const m2e::RigPlacement& layout,bool expect_trim){
    std::cout<<"#468, the provisional condition made from the drawing, "<<tag<<": "<<m2e::RigLayoutLogFields(layout)<<"\n";
    const auto s=MakeSettingsOfRig("drawing-start-maker-"+tag,PortraitRigText(),PortraitRigRaster(),std::nullopt);
    const auto scene=MakeDrawingScene(s,layout);
    const RecalibrationJobRequest defaults;
    // T1a: the cameras carried from the revision in force leave no provisional condition (the premise of the rest).
    const auto carried=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(!carried.condition.has_value() && carried.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::uncovered));
    // T1b/T1c: the pair with the drawing, each picture drawn through its camera as it really stands.
    const auto left=DrawDocument(scene.truth[0]),right=DrawDocument(scene.truth[1]);
    const auto made=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    std::cout<<"  wide_ran="<<made.wide_ran<<" wide_determined="<<made.wide_determined<<" wide_reason="<<(made.wide_reason.empty()?"-":made.wide_reason)
             <<" wide_tiles="<<made.wide_tiles<<" left_trim_mm="<<made.left_trim_mm<<" refusal_detail="<<made.outcome.detail<<"\n";
    CHECK(made.wide_ran && made.wide_determined);
    CHECK(made.outcome.condition.has_value() && !made.outcome.refusal.has_value());
    if(!made.outcome.condition)return;
    const auto& made_condition=*made.outcome.condition;
    const auto& condition=made_condition.loaded->condition;
    // The parent is the revision on disk; the placement is the asked one; the sample's own composite is not made here.
    CHECK(made_condition.parent_sha256==s.loaded.file_sha256 && made_condition.provisional_sha256.size()==64 && made_condition.provisional_sha256!=s.loaded.file_sha256);
    CHECK(m2e::PlacementOfCondition(condition)==layout);
    // The right camera stands where the drawing says: within a millimetre of the camera as it really stands, in the whole overlap.
    const auto cameras=CamerasByAlias(made_condition,layout);
    const std::size_t right_alias=m2e::RegisteredIndexAt(layout,m2e::RigSide::right);
    CHECK(CameraGapMm(cameras[right_alias].document_to_image,scene.truth[1].document_to_image,kOverlapPoints)<1.0);
    CHECK(CameraGapMm(cameras[m2e::RegisteredIndexAt(layout,m2e::RigSide::left)].document_to_image,scene.carried[0].document_to_image,kOverlapPoints)<0.001);
    // The left edge: pulled in until the left camera sees every row (5 mm inside the first column it sees), only when it did not.
    const auto& n_raster=s.loaded.condition.raster;
    const double trimmed_mm=static_cast<double>(condition.raster.region_um.left-n_raster.region_um.left)/1000.0;
    CHECK(std::abs(trimmed_mm-made.left_trim_mm)<1e-9);
    if(expect_trim)CHECK(std::abs(made.left_trim_mm-59.4)<1.0);
    else CHECK(made.left_trim_mm==0.0 && condition.raster.region_um.left==n_raster.region_um.left);
    CHECK(condition.raster.dpi==n_raster.dpi);
    // The right edge follows the right side of the right camera's cover: it moves by what that side moved from the revision in force (B unturned, its
    // cover ending at 1388 mm) to the camera as it stands (ending at 1065.6 mm), so 1180 - 322.4 = 857.6 mm for the portrait scene. Worked out by hand.
    const double right_mm=static_cast<double>(condition.raster.region_um.right)/1000.0;
    std::cout<<"  raster left="<<condition.raster.region_um.left/1000.0<<" right="<<right_mm<<" seam_column="<<condition.seam.column<<"\n";
    if(expect_trim)CHECK(std::abs(right_mm-857.6)<5.0);
    // The seam is in the real overlap: the column counts pixels of the new raster, whose left edge moved.
    const double seam_mm=static_cast<double>(condition.raster.region_um.left)/1000.0+condition.seam.column*25.4/condition.raster.dpi;
    const double overlap_left=std::max(574.4,expect_trim?0.0:32.0);
    CHECK(seam_mm>overlap_left && seam_mm<(expect_trim?645.6:768.0));
    // The same input makes the same condition (the SHA-256 of its record).
    const auto again=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    CHECK(again.outcome.condition.has_value() && again.outcome.condition && again.outcome.condition->provisional_sha256==made_condition.provisional_sha256);
}

// T1d: the raster seen from the left, on its own (fast).
void RasterSeenFromTheLeft(){
    std::cout<<"#468, the raster seen from the left\n";
    const auto s=MakeSettingsOfRig("drawing-start-left-settings",PortraitRigText(),PortraitRigRaster(),std::nullopt);
    const auto& raster=s.loaded.condition.raster;
    const auto binding=m2e::BindFixedCompositeProfileV3(s.loaded.condition,s.profile,kHash);
    // Today's A (nothing turned): its cover starts at 32 mm, left of the raster: nothing is removed and the raster is the same to the byte.
    {
        const auto seen=rc::RasterSeenFromTheLeftBy(raster,binding.parameters.camera_a,m2e::kProvisionalLeftMarginMm);
        CHECK(seen.has_value() && seen->removed_columns==0 && SameRaster(seen->raster,raster));
    }
    const auto scene=MakeDrawingScene(s,rig_turn_cases_detail::Placed(rig_turn_cases_detail::A,1,rig_turn_cases_detail::B,1));
    // A turned a quarter covers from 154.4 mm: the left edge moves in, to 5 mm inside the first column it sees; the right edge, the rows and the DPI stay.
    {
        const auto seen=rc::RasterSeenFromTheLeftBy(raster,scene.carried[0],m2e::kProvisionalLeftMarginMm);
        CHECK(seen.has_value());
        if(seen){
            CHECK(seen->removed_columns>0);
            CHECK(seen->raster.region_um.right==raster.region_um.right && seen->raster.region_um.top==raster.region_um.top && seen->raster.region_um.bottom==raster.region_um.bottom);
            CHECK(seen->raster.dpi==raster.dpi && seen->raster.height_pixels==raster.height_pixels);
            CHECK(seen->raster.region_um.left>raster.region_um.left && seen->raster.width_pixels<raster.width_pixels);
            const double moved_mm=static_cast<double>(seen->raster.region_um.left-raster.region_um.left)/1000.0;
            CHECK(std::abs(moved_mm-59.4)<1.0);
            // The removed columns are the width that was lost, to a pixel.
            CHECK(std::abs(static_cast<int>(raster.width_pixels)-static_cast<int>(seen->raster.width_pixels)-static_cast<int>(seen->removed_columns))<=1);
        }
    }
    // A camera that sees no row of the raster: nothing to pull in to.
    {
        auto blind=scene.carried[0].document_to_image;
        blind[2]+=5000*blind[0];blind[5]+=5000*blind[3];blind[8]+=5000*blind[6];
        const render::CameraProjection camera(scene.carried[0].intrinsics,scene.carried[0].distortion,blind);
        CHECK(!rc::RasterSeenFromTheLeftBy(raster,camera,m2e::kProvisionalLeftMarginMm).has_value());
    }
}

// T1e: the whole job, on the product's own reading and proposal. The cameras really stand where the scene says; the mat is drawn as each camera
// sees it, the pair with the drawing as the document through the same cameras.
void DrawingStartWholePath(){
    std::cout<<"#468, the whole path from a pair with the drawing\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(A,1,B,1);
    const auto s=MakeSettingsOfRig("drawing-start-settings",PortraitRigText(),PortraitRigRaster(),kWholePathLinePx);
    // The right camera stands 300 mm further left than the carried one here (its cover is 474.4 to 965.6 mm, an overlap of 171 mm with A's). With
    // the 71 mm of the scenes above the check of a new condition refuses, as it should: the seam and half the blend width have to stay inside both
    // covers at every end of the condition's range (the pose, and the paper lifted and sloped), and 35 mm on each side is not enough for it.
    const auto scene=MakeDrawingScene(s,layout,300.0);
    const auto mat=ps::WriteFrames(NewFolder("drawing-start-mat"),DrawMat(scene.truth[0],0.0),DrawMat(scene.truth[1],0.0));
    const auto pair=ps::WriteFrames(NewFolder("drawing-start-pair"),DrawDocument(NudgedCamera(scene.truth[0],0.0)),DrawDocument(NudgedCamera(scene.truth[1],0.0)));
    TurnSeen seen;
    auto request=TurnRequest(s,"drawing-start",pair,mat,layout,seen);
    request.computation=RealGridComputation(seen);   // the reading, the proposal and the re-making of the provisional condition are the product's
    // The product's own proposal, with what it says when it refuses (the job keeps the code alone).
    request.computation.propose_from_mat=[](const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha,std::int64_t root_bottom_um){
        auto proposal=rc::ProposeRecalibrationFromMat(in,readings,mat_sha,root_bottom_um);
        if(!proposal.detail.empty())std::cerr<<"  the proposal says: "<<proposal.detail<<'\n';
        return proposal;
    };
    const auto before=Snapshot(s.folder);
    std::optional<RecalibrationJobOutcome> outcome;
    try{outcome=RunRecalibrationJob(request);}
    catch(const std::exception& error){std::cerr<<"  the job threw: "<<error.what()<<'\n';}
    CHECK(outcome.has_value());
    if(!outcome)return;
    const auto& o=*outcome;
    CHECK(Snapshot(s.folder)==before);   // the job reads the settings and writes nothing there
    if(!o.candidate){
        for(const auto& f:o.findings)std::cerr<<"  finding "<<f.code<<" "<<f.reason<<'\n';
        for(const auto& l:o.log_lines)std::cerr<<"  log "<<l<<'\n';
        CHECK(o.candidate.has_value());
        return;
    }
    CHECK(seen.from_drawing==1 && o.provisional_from_drawing);
    CHECK(o.facts.drawing_start_left_trim_mm.has_value() && o.facts.drawing_start_left_trim_mm && std::abs(*o.facts.drawing_start_left_trim_mm-59.4)<1.0);
    // The candidate is in the new placement and its parent is the revision on disk, never the provisional condition made from the drawing.
    const auto& candidate=*o.candidate;
    CHECK(m2e::PlacementOfCondition(candidate.condition)==layout);
    CHECK(candidate.condition.revision.parent_sha256==std::optional<std::string>(s.loaded.file_sha256) && o.parent_sha256==s.loaded.file_sha256);
    CHECK(o.provisional_sha256.size()==64 && o.provisional_sha256!=s.loaded.file_sha256 && candidate.condition.revision.parent_sha256!=std::optional<std::string>(o.provisional_sha256));
    // The three lines of the log, in this order, and the report's word.
    {
        std::size_t refused=o.log_lines.size(),from_drawing=o.log_lines.size(),started=o.log_lines.size();
        for(std::size_t i=0;i<o.log_lines.size();++i){
            if(refused==o.log_lines.size() && Has(o.log_lines[i],"recalibration_provisional_refused"))refused=i;
            if(from_drawing==o.log_lines.size() && Has(o.log_lines[i],"recalibration_provisional_from_drawing=1 "))from_drawing=i;
            if(started==o.log_lines.size() && Has(o.log_lines[i],"recalibration_provisional_start provisional_sha256="+o.provisional_sha256))started=i;
        }
        CHECK(refused<from_drawing && from_drawing<started && started<o.log_lines.size());
        CHECK(!HasLine(o.log_lines,"recalibration_provisional_from_drawing_refused"));
        const auto report=ReadAll(request.staging_folder/"recalibration-report.json");
        CHECK(Has(report,"\"provisionalFromDrawing\":true") && Has(report,"\"provisionalConditionSha256\":\""+o.provisional_sha256+"\""));
    }
}

// ==== #470: a camera turned a quarter sees a range of another shape; the range is decided anew from what the two cameras see ==============
// Each camera of the turn rig covers 736 mm x 491.2 mm of the table (7360 x 4912 pixels at 10 pixels to the millimetre) about its principal
// point (X = 620 mm for CAM-A, 680 mm for CAM-B, Y = 240 mm): X from 252 to 988 mm (A) or from 312 to 1048 mm (B), and Y from -5.6 to 485.6 mm.
// Turned a quarter it covers 491.2 mm x 736 mm: X from 374.4 to 865.6 mm (A) or from 434.4 to 925.6 mm (B), and Y from -128 to 608 mm.
// Revision 1's raster is the rows from 100 to 260 mm. A camera sees a point 24 raw pixels (2.4 mm here) inside every side of its sensor
// (kRasterAnewSensorEdgePx), and the left edge is put 5 mm and two pixels inside the left camera's first seen column (kRasterAnewLeftMarginMm):
// 7.6 mm inside the side of its cover. The right camera's sides come in by its pose range (10 mm, 2 degrees and 5 % about a centre at most 368 mm away,
// and the tilt): by less than 60 mm. Every number in the checks is worked out by hand from these matrices; none is a measured value.
constexpr std::int64_t kSheetWidthUm=1189000,kSheetHeightUm=841000;   // the fixture profile's documentPlane (A0, landscape)
constexpr double kPoseRangeComesInMm=60.0;
double MmOfUm(std::int64_t um){return static_cast<double>(um)/1000.0;}
bool SeenBy(const render::OutputToCamera& map,std::uint32_t x,std::uint32_t y){
    render::Point raw{};
    try{if(!map({static_cast<double>(x),static_cast<double>(y)},raw))return false;}
    catch(const std::invalid_argument&){return false;}
    return std::isfinite(raw.x) && std::isfinite(raw.y) && raw.x>=0.0 && raw.y>=0.0 &&
        raw.x<static_cast<double>(a0::m2::kD810SensorWidthPixels) && raw.y<static_cast<double>(a0::m2::kD810SensorHeightPixels);
}
// What a range decided anew has to hold (A3): it is inside what the two cameras see, which may be beyond the sheet (it is not held at the
// sheet's edges; the profile reads a range up to one sheet beyond the sheet): with the cameras of its own profile, every pixel up to the seam
// is seen by the left camera and every pixel from the seam on by the right one (the four edges in full, the inside on every fifth row and
// column); and the creation check holds for the record, with the design constants of layer 2 that the calibration gives it.
void CheckRangeAnew(const m2e::FixedCompositeConditionV3& condition,const std::string& profile_bytes,const std::string& what){
    const auto& r=condition.raster;
    CHECK(r.region_um.left>=-kSheetWidthUm && r.region_um.top>=-kSheetHeightUm && r.region_um.right<=2*kSheetWidthUm && r.region_um.bottom<=2*kSheetHeightUm);
    const auto binding=m2e::BindFixedCompositeProfileV3(condition,profile_bytes,kHash);
    const auto left=render::DocumentOutputToCamera(r,binding.parameters.camera_a),right=render::DocumentOutputToCamera(r,binding.parameters.camera_b);
    const std::uint32_t seam=condition.seam.column;
    CHECK(seam>0 && seam<r.width_pixels);
    const auto seen=[&](std::uint32_t x,std::uint32_t y){return (x>seam || SeenBy(left,x,y)) && (x<seam || SeenBy(right,x,y));};
    std::size_t unseen=0;
    for(std::uint32_t y=0;y<r.height_pixels;++y){
        const bool edge=y==0 || y+1==r.height_pixels;
        if(edge || y%5==0)for(std::uint32_t x=0;x<r.width_pixels;x+=edge?1:5)if(!seen(x,y))++unseen;
        if(!seen(0,y))++unseen;
        if(!seen(r.width_pixels-1,y))++unseen;
    }
    if(unseen)std::cerr<<"  "<<what<<": "<<unseen<<" of the pixels looked at are not seen\n";
    CHECK(unseen==0);
    const m2e::LayerTwoStrainDesignV3 layer_two{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px,m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
    bool holds=true;
    try{m2e::MakeFixedCompositeCreationCheckV3(nullptr,m2e::CreationCheckOptionsV3{layer_two})(condition,binding);}
    catch(const std::invalid_argument& error){holds=false;std::cerr<<"  "<<what<<": the creation check refuses it: "<<error.what()<<'\n';}
    CHECK(holds);
}
bool SameOutcome(const m2e::ProvisionalOutcome& a,const m2e::ProvisionalOutcome& b){
    if(a.condition.has_value()!=b.condition.has_value() || a.refusal!=b.refusal || a.detail!=b.detail)return false;
    return !a.condition || (a.condition->provisional_sha256==b.condition->provisional_sha256 && a.condition->profile_bytes==b.condition->profile_bytes &&
        a.condition->parent_sha256==b.condition->parent_sha256);
}

// A7: where no range is decided anew, the condition that the view draws with is the one the calibration starts from, to the byte.
void ViewRangeAsBefore(){
    std::cout<<"#470, the view's condition is the calibration's own start where no range is decided anew\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto s=MakeTurnRigSettings("view-as-before");
    const RecalibrationJobRequest defaults;
    const auto n=m2e::PlacementOfCondition(s.loaded.condition);
    const auto same=[&](const m2e::RigPlacement& layout,rc::RasterPlacement raster,rc::SeamPlacement seam){
        return SameOutcome(m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,raster,seam,kHash),
            m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,raster,seam,kHash));
    };
    // No side turned by an odd count, in the placement or against revision 1: the bodies swapped, a half turn of both or of one.
    for(const auto& layout:{Placed(B,0,A,0),Placed(A,2,B,2),Placed(B,2,A,2),Placed(A,2,B,0),Placed(A,0,B,2)}){
        CHECK(!rc::RasterIsDecidedAnew(layout,n,defaults.raster,defaults.seam));
        CHECK(same(layout,defaults.raster,defaults.seam));
    }
    // A range that is not decided anew stays inside the sheet, or inside the revision on disk where that one already lies beyond the sheet
    // (the provisional condition of such a range is refused with "profile-over-raster" otherwise, as it was before a range could leave the sheet).
    {
        const auto& in=s.loaded.condition.raster;   // 560 to 740 mm, the rows from 100 to 260 mm
        const auto at=[&](std::int64_t left,std::int64_t top,std::int64_t right,std::int64_t bottom){auto r=in;r.region_um=render::DocumentRegionUm{left,top,right,bottom};return r;};
        CHECK(rc::RasterWithinSheetOrParent(in,in,s.profile) && rc::RasterWithinSheetOrParent(at(0,0,kSheetWidthUm,kSheetHeightUm),in,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(at(560000,100000,kSheetWidthUm+1,260000),in,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(at(560000,100000,740000,kSheetHeightUm+1),in,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(at(-1,100000,740000,260000),in,s.profile) && !rc::RasterWithinSheetOrParent(at(560000,-1,740000,260000),in,s.profile));
        const auto beyond=at(-5000,-128000,kSheetWidthUm+2000,kSheetHeightUm+3000);   // a revision whose range was decided anew
        CHECK(rc::RasterWithinSheetOrParent(beyond,beyond,s.profile) && rc::RasterWithinSheetOrParent(at(-5000,-128000,740000,260000),beyond,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(at(-5001,-128000,740000,260000),beyond,s.profile) && !rc::RasterWithinSheetOrParent(at(0,-128001,740000,260000),beyond,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(at(0,0,kSheetWidthUm+2001,260000),beyond,s.profile) && !rc::RasterWithinSheetOrParent(at(0,0,740000,kSheetHeightUm+3001),beyond,s.profile));
        CHECK(!rc::RasterWithinSheetOrParent(in,in,"not a profile"));
    }
    // A quarter turn with the raster kept or the seam kept: the calibration's own rules are not the ones asked, and nothing is decided anew.
    const auto quarter=Placed(A,1,B,1);
    const std::array<std::pair<rc::RasterPlacement,rc::SeamPlacement>,3> kept{{{rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous},
        {rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::keep_previous},{rc::RasterPlacement::keep,rc::SeamPlacement::band_center}}};
    for(const auto& k:kept){
        CHECK(!rc::RasterIsDecidedAnew(quarter,n,k.first,k.second));
        CHECK(same(quarter,k.first,k.second));
    }
    // The rule itself: a side with an odd count in the placement (also when the revision on disk has the same placement), or a side whose count
    // differs from the revision's by an odd number (the cameras put back upright, or turned on from a quarter to a half).
    CHECK(rc::RasterIsDecidedAnew(quarter,n,defaults.raster,defaults.seam) && rc::RasterIsDecidedAnew(Placed(A,1,B,0),n,defaults.raster,defaults.seam) &&
        rc::RasterIsDecidedAnew(Placed(A,0,B,3),n,defaults.raster,defaults.seam));
    CHECK(rc::RasterIsDecidedAnew(quarter,quarter,defaults.raster,defaults.seam) && rc::RasterIsDecidedAnew(n,quarter,defaults.raster,defaults.seam) &&
        rc::RasterIsDecidedAnew(Placed(A,2,B,2),quarter,defaults.raster,defaults.seam));
    CHECK(!rc::RasterIsDecidedAnew(Placed(A,2,B,2),n,defaults.raster,defaults.seam) && !rc::RasterIsDecidedAnew(n,Placed(B,2,A,2),defaults.raster,defaults.seam));
}

// A1 and A3: the view's range on a placement with a camera turned a quarter. `left_mm` is where the left edge is put, `right_mm` and `bottom_mm`
// where the cover of the cameras ends, `top_mm` where the cover of both begins (negative: above the sheet's top edge, which is 0), and
// `top_comes_in_mm` by how much the top edge may lie below that at most (the right camera's pose range where its side is the one that ends
// the rows, two pixels and a rounding where the left camera's is).
struct AnewEdges {double left_mm,right_mm,bottom_mm,top_mm,top_comes_in_mm;};
void ViewRangeDecidedAnew(const std::string& tag,const m2e::RigPlacement& layout,const AnewEdges& expect){
    std::cout<<"#470, the range of the view decided anew, "<<tag<<": "<<m2e::RigLayoutLogFields(layout)<<"\n";
    const auto s=MakeTurnRigSettings("view-anew-"+tag);
    const RecalibrationJobRequest defaults;
    CHECK(rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(s.loaded.condition),defaults.raster,defaults.seam));
    const auto start=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    const auto began=std::chrono::steady_clock::now();
    const auto view=m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    const std::chrono::duration<double,std::milli> took=std::chrono::steady_clock::now()-began;
    std::cout<<"view_range_anew_time "<<m2e::RigLayoutLogFields(layout)<<" ms="<<took.count()<<"\n";
    CHECK(start.condition.has_value() && view.condition.has_value() && !view.refusal.has_value());
    if(!start.condition || !view.condition){std::cerr<<"  refused: '"<<start.detail<<"' '"<<view.detail<<"'\n";return;}
    const auto& n=s.loaded.condition.raster;
    const auto& kept=start.condition->loaded->condition.raster;
    const auto& made=*view.condition;
    const auto& condition=made.loaded->condition;
    const auto& r=condition.raster;
    std::cout<<"  raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)<<" bottom="<<MmOfUm(r.region_um.bottom)
             <<" px="<<r.width_pixels<<"x"<<r.height_pixels<<" seam_column="<<condition.seam.column<<"\n";
    // The calibration's own start keeps revision 1's rows (it only ever gives rows up); the view's range is another one.
    CHECK(kept.region_um.top>=n.region_um.top && kept.region_um.bottom<=n.region_um.bottom);
    CHECK(made.provisional_sha256!=start.condition->provisional_sha256 && made.provisional_sha256.size()==64);
    CHECK(made.parent_sha256==s.loaded.file_sha256 && m2e::PlacementOfCondition(condition)==layout);
    CHECK(condition.seam.origin==m2e::FixedSeamOrigin::band_center_provisional);
    // It reaches above and below revision 1's rows: from the top that both cameras see (above the sheet's own top edge where they see that)
    // to where their cover ends at the bottom, and from 5 mm inside the left camera's cover to the right camera's right side.
    CHECK(r.dpi==n.dpi && r.region_um.top<n.region_um.top && r.region_um.bottom>n.region_um.bottom);
    CHECK(MmOfUm(r.region_um.top)>=expect.top_mm-0.1 && MmOfUm(r.region_um.top)<expect.top_mm+expect.top_comes_in_mm);
    CHECK(MmOfUm(r.region_um.bottom)>expect.bottom_mm-kPoseRangeComesInMm && MmOfUm(r.region_um.bottom)<=expect.bottom_mm+0.1);
    CHECK(std::abs(MmOfUm(r.region_um.left)-expect.left_mm)<2.0);
    CHECK(MmOfUm(r.region_um.right)>expect.right_mm-kPoseRangeComesInMm && MmOfUm(r.region_um.right)<=expect.right_mm+0.1);
    CheckRangeAnew(condition,made.profile_bytes,"the view's range of "+tag);
    // The joined live view can be planned over the range, with the nominal S and the pictures turned as the placement says: no output pixel
    // falls outside both turned live frames (a camera sees a point only kRasterAnewSensorEdgePx inside its sensor's sides).
    {
        const auto plan=PlanFixedPreviewV3(*made.loaded,m2e::SideTurnsOf(layout),640,424);
        if(plan.skip)std::cerr<<"  the live plan over the range of "<<tag<<" is refused: "<<plan.detail<<'\n';
        CHECK(!plan.skip);
    }
    // Once: the narrower base (not beyond the sheet's right edge, no guard around the sensor), which the calibration and the view fall back
    // to, still gives a range that begins above the sheet's top edge; and the rows that both cameras see are told for the log (2.4 mm inside
    // the cover at the top and at the bottom).
    if(tag=="a1-b1"){
        const m2e::LayerTwoStrainDesignV3 layer_two{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px,m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
        const auto& bound=made.loaded->profile;
        rc::RangeAnewSeen seen{};
        const auto narrow=rc::ProposeRasterAnewForCameras(condition,bound,made.profile_bytes,bound.parameters.camera_a,bound.parameters.camera_b,
            rc::kRasterAnewLeftMarginMm,layer_two,rc::AnewBase::right_in_sheet,&seen);
        CHECK(narrow.has_value());
        if(narrow){
            std::cout<<"  from the narrower base: raster mm left="<<MmOfUm(narrow->region_um.left)<<" top="<<MmOfUm(narrow->region_um.top)<<" right="
                     <<MmOfUm(narrow->region_um.right)<<" bottom="<<MmOfUm(narrow->region_um.bottom)<<"\n";
            CHECK(narrow->region_um.right<=kSheetWidthUm && narrow->dpi==r.dpi);
            CHECK(MmOfUm(narrow->region_um.top)>=expect.top_mm-0.1 && MmOfUm(narrow->region_um.top)<expect.top_mm+expect.top_comes_in_mm);
            CHECK(MmOfUm(narrow->region_um.bottom)>expect.bottom_mm-kPoseRangeComesInMm && MmOfUm(narrow->region_um.bottom)<=expect.bottom_mm+0.1);
        }
        CHECK(std::abs(seen.top_mm-(expect.top_mm+2.4))<0.5 && std::abs(seen.bottom_mm-(expect.bottom_mm-2.4))<0.5);
    }
    // The same input makes the same condition.
    const auto again=m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(again.condition.has_value() && again.condition && again.condition->provisional_sha256==made.provisional_sha256);
}

// The bottom cut that the job's report says and the root's bottom that it was counted from ("bottomCut":{"looked":true,"mm":<n>,"rootBottomUm":<n>}).
std::optional<std::pair<double,std::int64_t>> BottomCutOfReport(const std::string& text){
    const std::string head="\"bottomCut\":{\"looked\":true,\"mm\":",root=",\"rootBottomUm\":";
    const auto at=text.find(head);
    if(at==std::string::npos)return std::nullopt;
    const auto comma=text.find(root,at),end=text.find('}',at);
    if(comma==std::string::npos || end==std::string::npos || comma>end)return std::nullopt;
    try{
        return std::pair<double,std::int64_t>{std::stod(text.substr(at+head.size(),comma-at-head.size())),
            static_cast<std::int64_t>(std::stoll(text.substr(comma+root.size(),end-comma-root.size())))};
    }catch(const std::exception&){return std::nullopt;}
}

// A2, A5 and A6: three calibrations in a row on one settings folder, each confirmed before the next.
//  1. Both cameras turned a quarter, calibrated by the rule before #470 (the proposal is the product's with Inputs::raster_anew cleared, which is
//     what a build before #470 did): the candidate keeps revision 1's rows.
//  2. The same placement calibrated again by the product's own proposal: the placement of the revision on disk has a side with an odd count,
//     so the range is decided anew and reaches above and below the rows of revision 2.
//  3. The cameras put back upright (the placement of revision 1): the range is decided anew again, now for the cover of the upright cameras.
// The bottom cut is counted from revision 1's bottom every time, and is 0 once the range ends below it.
void QuarterTurnChain(){
    std::cout<<"#470, both cameras turned a quarter: calibrated by the rule before, calibrated again, and put back upright\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(A,1,B,1);
    const auto s=MakeTurnRigSettings("anew-chain-settings",kWholePathLinePx);
    const auto revisions=s.folder/std::string(m2e::kFixedCompositeRevisionFolderName);
    const auto first=s.loaded.condition.raster;
    const auto turned=CamerasByAlias(ProvisionalOf(s,layout),layout);   // where the two bodies stand, turned
    const auto upright_binding=m2e::BindFixedCompositeProfileV3(s.loaded.condition,s.profile,kHash);
    const std::array<render::CameraProjection,2> upright{upright_binding.parameters.camera_a,upright_binding.parameters.camera_b};
    const auto candidate_of=[](RealMatRun& run)->const rc::Candidate*{
        CHECK(run.outcome.has_value());
        if(!run.outcome)return nullptr;
        if(!run.outcome->candidate || !CheckPassed(*run.outcome))SayRealMatRun(run);
        CHECK(run.outcome->candidate.has_value());
        if(!run.outcome->candidate)return nullptr;
        CHECK(CheckPassed(*run.outcome));
        return &*run.outcome->candidate;
    };
    const auto confirm=[&](const RealMatRun& run,std::uint32_t sequence)->std::optional<ps::Settings>{
        const auto confirmed=ConfirmRecalibration(*run.outcome,s.folder,kHash,{true});
        if(!confirmed.written)std::cerr<<"  the confirmation stopped: "<<confirmed.reason<<'\n';
        CHECK(confirmed.written && confirmed.sequence==sequence);
        if(!confirmed.written)return std::nullopt;
        auto loaded=m2e::LoadActiveFixedCompositeRevisionV3(revisions,kHash);
        CHECK(loaded.has_value() && loaded && loaded->condition.revision.sequence==sequence);
        if(!loaded)return std::nullopt;
        return ps::Settings{s.folder,std::move(*loaded),run.outcome->candidate->profile_bytes};
    };
    const auto say=[](const char* what,const render::OutputRaster& r){
        std::cout<<"  "<<what<<": raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)
                 <<" bottom="<<MmOfUm(r.region_um.bottom)<<" px="<<r.width_pixels<<"x"<<r.height_pixels<<"\n";
    };
    const auto cut_of=[](const RealMatRun& run){return BottomCutOfReport(ReadAll(run.request.staging_folder/"recalibration-report.json"));};

    // 1. by the rule before
    RealMatRun before{s,std::nullopt};
    RunRealMatPathWith(before,"chain-before",layout,turned,0.0,0,[](RecalibrationJobRequest& request){
        request.computation.propose_from_mat=[](const rc::Inputs& in,const std::array<rc::MatGridReading,2>& readings,const std::array<std::string,2>& mat_sha,std::int64_t root_bottom_um){
            auto as_before=in;
            as_before.raster_anew=false;
            return rc::ProposeRecalibrationFromMat(as_before,readings,mat_sha,root_bottom_um);
        };
    });
    const auto* second_candidate=candidate_of(before);
    if(!second_candidate)return;
    const auto second=second_candidate->condition.raster;
    say("by the rule before",second);
    CHECK(second.region_um.top>=first.region_um.top && second.region_um.bottom<=first.region_um.bottom);
    CHECK(HasLine(before.outcome->log_lines,"recalibration_mat_range anew=0 fallback=-"));
    const auto s2=confirm(before,2);
    if(!s2)return;

    // 2. the same placement again
    RealMatRun again{*s2,std::nullopt};
    RunRealMatPathWith(again,"chain-again",layout,turned,0.0,0);
    const auto* third_candidate=candidate_of(again);
    if(!third_candidate)return;
    const auto third=third_candidate->condition.raster;
    say("calibrated again",third);
    CHECK(third_candidate->condition.revision.sequence==3 && third_candidate->condition.revision.parent_sha256==std::optional<std::string>(s2->loaded.file_sha256));
    CHECK(m2e::PlacementOfCondition(third_candidate->condition)==layout);
    CHECK(HasLine(again.outcome->log_lines,"recalibration_mat_range anew=1 fallback=-"));
    CHECK(third.dpi==second.dpi && third.region_um.top<second.region_um.top && third.region_um.bottom>second.region_um.bottom);
    // The turned cameras see from 128 mm above the sheet's top edge: the range begins there (less the right camera's pose range), not at 0.
    CHECK(MmOfUm(third.region_um.top)>=-128.1 && MmOfUm(third.region_um.top)<kPoseRangeComesInMm-128.0);
    CHECK(MmOfUm(third.region_um.bottom)>608.0-kPoseRangeComesInMm && MmOfUm(third.region_um.bottom)<=608.1);
    CHECK(std::abs(MmOfUm(third.region_um.left)-382.0)<2.0 && MmOfUm(third.region_um.right)>925.6-kPoseRangeComesInMm && MmOfUm(third.region_um.right)<=925.7);
    CHECK(SameRaster(third,third_candidate->binding.parameters.raster));
    CheckRangeAnew(third_candidate->condition,third_candidate->profile_bytes,"the second calibration");
    {
        const auto cut=cut_of(again);
        CHECK(cut.has_value() && cut && cut->first==0.0 && cut->second==first.region_um.bottom);
    }
    const auto s3=confirm(again,3);
    if(!s3)return;

    // 3. back upright
    RealMatRun back{*s3,std::nullopt};
    RunRealMatPathWith(back,"chain-back",m2e::RigPlacement{},upright,0.0,0);
    if(back.outcome)std::cout<<"  back upright: provisional_from_drawing="<<back.outcome->provisional_from_drawing<<" made_from_drawing="<<back.seen.from_drawing<<"\n";
    const auto* fourth_candidate=candidate_of(back);
    if(!fourth_candidate)return;
    const auto fourth=fourth_candidate->condition.raster;
    say("back upright",fourth);
    CHECK(fourth_candidate->condition.revision.sequence==4 && fourth_candidate->condition.revision.parent_sha256==std::optional<std::string>(s3->loaded.file_sha256));
    CHECK(m2e::PlacementOfCondition(fourth_candidate->condition)==m2e::RigPlacement{});
    CHECK(HasLine(back.outcome->log_lines,"recalibration_mat_range anew=1 fallback=-"));
    // The upright cameras see the rows down to 485.6 mm only (B's top side comes in by its pose range), and X from 252 mm (A) to 1048 mm (B).
    // (the revision before it, number 3, has a top edge above the sheet: it was written and read back for this run.)
    CHECK(s3->loaded.condition.raster.region_um.top<0 && s3->loaded.condition.raster.region_um.top==third.region_um.top);
    CHECK(MmOfUm(fourth.region_um.top)>=-5.7 && MmOfUm(fourth.region_um.top)<kPoseRangeComesInMm-5.6);
    CHECK(MmOfUm(fourth.region_um.bottom)>485.6-kPoseRangeComesInMm && MmOfUm(fourth.region_um.bottom)<=485.7);
    CHECK(std::abs(MmOfUm(fourth.region_um.left)-259.6)<2.0 && MmOfUm(fourth.region_um.right)>1048.0-kPoseRangeComesInMm && MmOfUm(fourth.region_um.right)<=1048.1);
    CheckRangeAnew(fourth_candidate->condition,fourth_candidate->profile_bytes,"the calibration back upright");
    {
        const auto cut=cut_of(back);
        CHECK(cut.has_value() && cut && cut->first==0.0 && cut->second==first.region_um.bottom);
    }
    const auto s4=confirm(back,4);
    if(!s4)return;

    // 4. upright once more, the right camera turned a little since. No camera is turned a quarter, and the range is decided anew all the same
    // (the owner, 2026-12-27), held against the range that follows revision 4. A candidate either way, never a calibration that ends without one.
    for(const double rz_deg:{0.5,1.0}){
        cr::PoseParameters pose;
        pose.rz_deg=rz_deg;
        const std::array<render::CameraProjection,2> moved{upright[0],rc::CameraMovedBy(upright[1],pose)};
        RealMatRun once_more{*s4,std::nullopt};
        RunRealMatPathWith(once_more,rz_deg<0.75?"chain-moved-half":"chain-moved-one",m2e::RigPlacement{},moved,0.0,0);
        const auto* fifth_candidate=candidate_of(once_more);
        if(!fifth_candidate)continue;
        const auto fifth=fifth_candidate->condition.raster;
        say(rz_deg<0.75?"upright, right camera turned 0.5 deg":"upright, right camera turned 1 deg",fifth);
        CHECK(fifth_candidate->condition.revision.sequence==5 && fifth_candidate->condition.revision.parent_sha256==std::optional<std::string>(s4->loaded.file_sha256));
        CHECK(m2e::PlacementOfCondition(fifth_candidate->condition)==m2e::RigPlacement{});
        // The range is asked anew in every placement (the owner, 2026-12-27): the job writes the line of the range, with `keeps_rows=1` because no
        // camera is turned a quarter, and the range decided anew answers at once (it used to come only as the last stage, after the follow run).
        const bool decided_anew=HasLine(once_more.outcome->log_lines,"recalibration_mat_range anew=1");
        std::cout<<"  decided anew="<<decided_anew<<"\n";
        CHECK(HasLine(once_more.outcome->log_lines,"recalibration_mat_range ") && HasLine(once_more.outcome->log_lines," keeps_rows=1"));
        CHECK(!HasLine(once_more.outcome->log_lines,"fallback=follow:"));
        for(const auto& line:once_more.outcome->log_lines)if(line.rfind("recalibration_mat_range ",0)==0)std::cout<<"  "<<line<<"\n";
        if(decided_anew)CheckRangeAnew(fifth_candidate->condition,fifth_candidate->profile_bytes,"the calibration with the right camera turned a little");
        else{
            // The range decided anew would have given up more than the tolerance of revision 4's range, so the range that follows revision 4
            // answers (`fallback=rows`), and it holds revision 4's rows.
            const auto& fourth=s4->loaded.condition.raster.region_um;
            CHECK(HasLine(once_more.outcome->log_lines,"recalibration_mat_range anew=0 fallback=rows"));
            CHECK(fifth.region_um.top<=fourth.top+1000 && fifth.region_um.bottom>=fourth.bottom-1000);
        }
        // With the right camera turned by half a degree the range decided anew stays within the tolerance of revision 4's range, and answers.
        if(rz_deg<0.75)CHECK(decided_anew);
    }
}

// A4 and A10: no range can be decided anew, and the path runs again with the rows of the revision before. At 600 DPI the part of the plane
// that the two turned cameras can see at all has more pixels than a raster may have (render::kMaximumDecodedPixels), with the guard around
// the sensor (796.8 mm x 1104 mm, 18822 x 26078) and without it (551.2 mm x 736 mm, 13020 x 17385), so that the range decided anew does not
// exist from either base; the
// calibration that the rule before makes is still made, and the log says what the first run ended on. The line of the check is the whole
// path's in millimetres (0.5 pixels at 254 DPI).
void MatPathFallsBack(){
    std::cout<<"#470, no range can be decided anew: the path runs with the rows of the revision before\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(A,1,B,1);
    const auto raster=ps::Raster(560000,100000,740000,260000,600);
    const auto s=MakeSettingsOfRig("anew-fallback-settings",TurnRigText(),raster,kWholePathLinePx*600.0/254.0);
    const RecalibrationJobRequest defaults;
    CHECK(rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(s.loaded.condition),defaults.raster,defaults.seam));
    // The view: the calibration's own start, to the byte.
    const auto start=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(start.condition.has_value());
    CHECK(SameOutcome(start,m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash)));
    if(!start.condition)return;
    RealMatRun run{s,*start.condition};
    RunRealMatPath(run,"fallback",layout,0.0);
    CHECK(run.outcome.has_value());
    if(!run.outcome)return;
    const auto& o=*run.outcome;
    std::size_t said=0;
    for(const auto& l:o.log_lines)
        if(l.rfind("recalibration_mat_range ",0)==0){
            ++said;
            std::cout<<"  "<<l<<"\n";
            // Both runs with a range decided anew ended on "range-anew": the first base, then the narrower one.
            CHECK(l.rfind("recalibration_mat_range anew=0 fallback=",0)==0 && Has(l,":range-anew|") && Has(l,":range-anew base=-"));
        }
    CHECK(said==1);
    if(!o.candidate){
        SayRealMatRun(run);
        CHECK(o.candidate.has_value());
        return;
    }
    if(!CheckPassed(o))SayRealMatRun(run);
    CHECK(CheckPassed(o));
    const auto& r=o.candidate->condition.raster;
    CHECK(r.dpi==raster.dpi && r.region_um.top>=raster.region_um.top && r.region_um.bottom<=raster.region_um.bottom);
    CHECK(m2e::PlacementOfCondition(o.candidate->condition)==layout);
}

// ==== #470: the provisional condition where the range that follows the revision cannot be kept, with no camera turned a quarter ==========
// A rig at the right end of the A0 sheet (1189 mm wide) whose two bodies have lenses with principal points that differ, so that swapping
// the bodies moves what each side sees although nothing is turned: A's matrix is x = 10 X - 4400.5 and B's x = 10 X - 9160.5, both
// y = 10 Y + 55.5 (10 pixels per mm, no distortion). In revision 1 (A on the left) the left camera sees X from 440 to 1176 mm and the right
// one X from 916 to 1652 mm, both Y from -5.6 to 485.6 mm. A body carried to the other side keeps its lens and takes the matrix of the
// side, so its picture moves by the difference of the two principal points. `a_cx` and `a_cy` are body A's principal point (B's is the
// fixture's, 3679.5 and 2455.5). Every number in the checks is worked out by hand from these matrices; none is a measured value.
std::string EdgeRigText(const std::string& a_cx,const std::string& a_cy){
    using ps::detail::WithMatrix;
    const auto first=[](std::string text,const std::string& from,const std::string& to){
        const auto at=text.find(from);
        if(at==std::string::npos)throw std::runtime_error("the fixture has no "+from);
        text.replace(at,from.size(),to);
        return text;
    };
    auto text=WithMatrix(WithMatrix(fixture,0,{10,0,-4400.5,0,10,55.5}),1,{10,0,-9160.5,0,10,55.5});
    text=first(text,"\"cxPixels\": 3679.5","\"cxPixels\": "+a_cx);   // CAM-A is the first camera of the fixture
    return first(text,"\"cyPixels\": 2455.5","\"cyPixels\": "+a_cy);
}
// The two cameras of the edge rig with the bodies swapped and nothing turned, by slot (the left one first), worked out by hand: each side
// keeps its matrix, moved by the principal point of the body that is there now less the one of the body that was (the matrices are affine).
std::array<render::CameraProjection,2> EdgeRigSwapped(const ps::Settings& s){
    const auto binding=m2e::BindFixedCompositeProfileV3(s.loaded.condition,s.profile,kHash);
    const auto& a=binding.parameters.camera_a;
    const auto& b=binding.parameters.camera_b;
    const auto moved=[](render::Matrix3 h,double dx,double dy){h[2]+=dx;h[5]+=dy;return h;};
    const double dx=b.intrinsics.cx_pixels-a.intrinsics.cx_pixels,dy=b.intrinsics.cy_pixels-a.intrinsics.cy_pixels;
    return {render::CameraProjection(b.intrinsics,b.distortion,moved(a.document_to_image,dx,dy)),
            render::CameraProjection(a.intrinsics,a.distortion,moved(b.document_to_image,-dx,-dy))};
}
// `camera` standing `mm` further left on the document (its matrix times [[1,0,mm],[0,1,0],[0,0,1]] from the right).
render::CameraProjection StandingFurtherLeft(const render::CameraProjection& camera,double mm){
    auto h=camera.document_to_image;
    h[2]+=mm*h[0];h[5]+=mm*h[3];h[8]+=mm*h[6];
    return render::CameraProjection(camera.intrinsics,camera.distortion,h);
}
const std::vector<render::Point> kEdgeRigOverlapPoints{{1060,150},{1100,200},{1140,250}};   // inside every overlap of the scenes below

// R6, the carried cameras: A's principal point is 300 pixels left of B's. With the bodies swapped the left camera sees X from 410 to 1146 mm
// and the right one from 946 to 1682 mm: the right side of the right camera's cover moved 30 mm to the right. Revision 1's range ends at
// 1185 mm, so the range that follows the right camera would end at 1215 mm, beyond the sheet's 1189 mm. Before #470 decided the range anew in
// every placement, that was the refusal "profile-over-raster" and the placement had no provisional condition.
void ProvisionalPastTheSheet(){
    std::cout<<"#470, the provisional condition where the followed range would leave the sheet (bodies swapped, nothing turned)\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(B,0,A,0);
    const auto raster=ps::Raster(1010000,100000,1185000,260000,254);   // 175 mm x 160 mm; the seam column 900 is X = 1100 mm
    const auto s=MakeSettingsOfRig("past-sheet-settings",EdgeRigText("3379.5","2455.5"),raster,std::nullopt);
    const RecalibrationJobRequest defaults;
    const auto& n=s.loaded.condition;
    // No side is turned by an odd count: the rule of the quarter turn asks for nothing, and the view takes the calibration's own way.
    CHECK(rc::RasterMayBeDecidedAnew(defaults.raster,defaults.seam) && !rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(n),defaults.raster,defaults.seam));
    // As before, under rules that are not the calibration's own: the followed range is refused, and a kept range is kept.
    const auto followed=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,rc::RasterPlacement::follow_camera_b,rc::SeamPlacement::keep_previous,kHash);
    CHECK(!followed.condition.has_value() && followed.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::invalid) && followed.detail=="profile-over-raster");
    const auto kept=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,rc::RasterPlacement::keep,rc::SeamPlacement::keep_previous,kHash);
    CHECK(kept.condition.has_value());
    if(kept.condition)CHECK(SameRaster(kept.condition->loaded->condition.raster,n.raster) && kept.condition->loaded->condition.seam.column==n.seam.column);
    // Under the calibration's own rules the range is decided anew instead of refusing.
    const auto made=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(made.condition.has_value() && !made.refusal.has_value());
    if(!made.condition){std::cerr<<"  refused: "<<made.detail<<"\n";return;}
    const auto& p=*made.condition;
    const auto& c=p.loaded->condition;
    const auto& r=c.raster;
    std::cout<<"  raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)<<" bottom="<<MmOfUm(r.region_um.bottom)
             <<" px="<<r.width_pixels<<"x"<<r.height_pixels<<" seam_column="<<c.seam.column<<"\n";
    CHECK(p.parent_sha256==s.loaded.file_sha256 && p.provisional_sha256.size()==64 && p.provisional_sha256!=s.loaded.file_sha256);
    CHECK(m2e::PlacementOfCondition(c)==layout && c.seam.origin==m2e::FixedSeamOrigin::band_center_provisional);
    // The cameras are the carried ones, as worked out by hand.
    const auto swapped=EdgeRigSwapped(s);
    CHECK(CameraGapMm(p.loaded->profile.parameters.camera_a.document_to_image,swapped[0].document_to_image,kEdgeRigOverlapPoints)<0.001);
    CHECK(CameraGapMm(p.loaded->profile.parameters.camera_b.document_to_image,swapped[1].document_to_image,kEdgeRigOverlapPoints)<0.001);
    // The range: beyond the sheet's right edge, as far as the right camera sees (1682 mm, less its pose range); from 5 mm inside what the
    // left camera sees (410 mm, seen 2.4 mm inside its sensor's side); above and below revision 1's rows, inside what both see.
    CHECK(r.dpi==n.raster.dpi && r.region_um.right>kSheetWidthUm);
    CHECK(MmOfUm(r.region_um.right)>1682.0-kPoseRangeComesInMm && MmOfUm(r.region_um.right)<=1682.1);
    CHECK(std::abs(MmOfUm(r.region_um.left)-417.5)<2.0);
    CHECK(r.region_um.top<n.raster.region_um.top && r.region_um.bottom>n.raster.region_um.bottom);
    CHECK(MmOfUm(r.region_um.top)>=-5.7 && MmOfUm(r.region_um.top)<-5.6+kPoseRangeComesInMm);
    CHECK(MmOfUm(r.region_um.bottom)<=485.7 && MmOfUm(r.region_um.bottom)>485.6-kPoseRangeComesInMm);
    // The seam is in the overlap of the swapped cameras (946 to 1146 mm).
    const double seam_mm=MmOfUm(r.region_um.left)+c.seam.column*25.4/r.dpi;
    CHECK(seam_mm>946.0 && seam_mm<1146.0);
    CheckRangeAnew(c,p.profile_bytes,"the range of the swapped edge rig");
    // The view's condition is the same one, and the same input makes it again.
    CHECK(SameOutcome(made,m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash)));
    const auto again=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(again.condition.has_value() && again.condition && again.condition->provisional_sha256==p.provisional_sha256);

    // The pair with the drawing, the right camera really standing 20 mm further left than the carried one (its cover ends at 1662 mm): the
    // range that follows it would end at 1195 mm, still beyond the sheet. Refused as before under rules that decide nothing anew, and
    // made over the range decided anew under the calibration's own.
    const auto truth_right=StandingFurtherLeft(swapped[1],20.0);
    const auto left=DrawDocument(swapped[0]),right=DrawDocument(truth_right);
    const auto drawn_before=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,rc::RasterPlacement::follow_camera_b,
        rc::SeamPlacement::keep_previous,kHash);
    CHECK(drawn_before.wide_determined && !drawn_before.outcome.condition.has_value() && drawn_before.outcome.detail=="profile-over-raster");
    const auto drawn=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    std::cout<<"  from the drawing: wide_determined="<<drawn.wide_determined<<" wide_reason="<<(drawn.wide_reason.empty()?"-":drawn.wide_reason)
             <<" left_trim_mm="<<drawn.left_trim_mm<<" refusal_detail="<<(drawn.outcome.detail.empty()?"-":drawn.outcome.detail)<<"\n";
    CHECK(drawn.wide_ran && drawn.wide_determined && drawn.outcome.condition.has_value() && !drawn.outcome.refusal.has_value());
    if(!drawn.outcome.condition)return;
    const auto& d=drawn.outcome.condition->loaded->condition;
    std::cout<<"  from the drawing: raster mm left="<<MmOfUm(d.raster.region_um.left)<<" top="<<MmOfUm(d.raster.region_um.top)<<" right="<<MmOfUm(d.raster.region_um.right)
             <<" bottom="<<MmOfUm(d.raster.region_um.bottom)<<"\n";
    CHECK(m2e::PlacementOfCondition(d)==layout && drawn.outcome.condition->parent_sha256==s.loaded.file_sha256);
    // The right camera stands where the drawing says (within a millimetre in the overlap), and the range ends where that camera's cover does.
    CHECK(CameraGapMm(drawn.outcome.condition->loaded->profile.parameters.camera_b.document_to_image,truth_right.document_to_image,kEdgeRigOverlapPoints)<1.0);
    CHECK(d.raster.region_um.right>kSheetWidthUm && MmOfUm(d.raster.region_um.right)>1662.0-kPoseRangeComesInMm-1.0 && MmOfUm(d.raster.region_um.right)<=1663.1);
    // The left camera saw revision 1's left edge: nothing was pulled in for it.
    CHECK(drawn.left_trim_mm==0.0);
    CheckRangeAnew(d,drawn.outcome.condition->profile_bytes,"the range of the swapped edge rig from the drawing");
}

// R6, no range can be decided anew: the same rig at 720 DPI, where what the two cameras see is larger than one image may be from either
// base. The refusal of the followed range is given back as it was.
void ProvisionalPastTheSheetNothingAnew(){
    std::cout<<"#470, the followed range would leave the sheet and no range can be decided anew: refused as before\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto s=MakeSettingsOfRig("past-sheet-fine-settings",EdgeRigText("3379.5","2455.5"),ps::Raster(1010000,100000,1185000,260000,720),std::nullopt);
    const RecalibrationJobRequest defaults;
    const auto made=m2e::MakeProvisionalCondition(s.loaded,s.profile,Placed(B,0,A,0),defaults.raster,defaults.seam,kHash);
    CHECK(!made.condition.has_value() && made.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::invalid) && made.detail=="profile-over-raster");
    CHECK(SameOutcome(made,m2e::MakeProvisionalConditionForView(s.loaded,s.profile,Placed(B,0,A,0),defaults.raster,defaults.seam,kHash)));
}

// R6, the start from the drawing where revision 1's range cannot be pulled in for the left camera: A's principal point is 300 pixels above
// B's. With the bodies swapped the left camera sees Y from -35.6 to 455.6 mm and the right one from 24.4 to 515.6 mm (X as in revision 1).
// Revision 1's rows run from 100 to 470 mm: the left camera sees none of the rows below 455.6 mm, on any column. Before #470 that was the
// refusal "left-edge-unseen" unless a camera was turned a quarter; now the start is made over the range decided anew.
void ProvisionalFromTheDrawingRowsUnseen(){
    std::cout<<"#470, the provisional condition from the drawing where the left camera does not see every row (bodies swapped, nothing turned)\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(B,0,A,0);
    const auto s=MakeSettingsOfRig("rows-unseen-settings",EdgeRigText("3679.5","2155.5"),ps::Raster(1010000,100000,1185000,470000,254),std::nullopt);
    const RecalibrationJobRequest defaults;
    const auto& n=s.loaded.condition;
    CHECK(!rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(n),defaults.raster,defaults.seam));
    const auto swapped=EdgeRigSwapped(s);
    // The premise: the range of revision 1 cannot be pulled in for the left camera.
    CHECK(!rc::RasterSeenFromTheLeftBy(n.raster,swapped[0],m2e::kProvisionalLeftMarginMm).has_value());
    const auto truth_right=StandingFurtherLeft(swapped[1],20.0);   // its cover: X from 896 to 1632 mm
    const auto left=DrawDocument(swapped[0]),right=DrawDocument(truth_right);
    // As before under rules that decide nothing anew.
    const auto before=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,rc::RasterPlacement::follow_camera_b,
        rc::SeamPlacement::keep_previous,kHash);
    CHECK(before.wide_determined && !before.outcome.condition.has_value() &&
        before.outcome.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::uncovered) && before.outcome.detail=="left-edge-unseen");
    const auto drawn=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    std::cout<<"  wide_determined="<<drawn.wide_determined<<" wide_reason="<<(drawn.wide_reason.empty()?"-":drawn.wide_reason)<<" left_trim_mm="<<drawn.left_trim_mm
             <<" refusal_detail="<<(drawn.outcome.detail.empty()?"-":drawn.outcome.detail)<<"\n";
    CHECK(drawn.wide_ran && drawn.wide_determined && drawn.outcome.condition.has_value() && !drawn.outcome.refusal.has_value());
    if(!drawn.outcome.condition)return;
    const auto& made=*drawn.outcome.condition;
    const auto& c=made.loaded->condition;
    const auto& r=c.raster;
    std::cout<<"  raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)<<" bottom="<<MmOfUm(r.region_um.bottom)
             <<" px="<<r.width_pixels<<"x"<<r.height_pixels<<" seam_column="<<c.seam.column<<"\n";
    CHECK(made.parent_sha256==s.loaded.file_sha256 && m2e::PlacementOfCondition(c)==layout && c.seam.origin==m2e::FixedSeamOrigin::band_center_provisional);
    CHECK(CameraGapMm(made.loaded->profile.parameters.camera_b.document_to_image,truth_right.document_to_image,kEdgeRigOverlapPoints)<1.0);
    // The rows are the ones that both cameras see: from where the right camera's cover begins (24.4 mm) to where the left one's ends (455.6 mm).
    CHECK(r.dpi==n.raster.dpi);
    CHECK(MmOfUm(r.region_um.top)>=24.3 && MmOfUm(r.region_um.top)<24.4+kPoseRangeComesInMm);
    CHECK(MmOfUm(r.region_um.bottom)<=455.7 && MmOfUm(r.region_um.bottom)>450.0);   // the left camera's side: no pose range comes off it
    // From 5 mm inside what the left camera sees (440 mm, seen 2.4 mm inside its sensor's side) to where the right camera's cover ends (1632 mm).
    CHECK(std::abs(MmOfUm(r.region_um.left)-447.5)<2.0);
    CHECK(MmOfUm(r.region_um.right)>1632.0-kPoseRangeComesInMm-1.0 && MmOfUm(r.region_um.right)<=1633.1);
    // The left edge was not pulled in from revision 1's (the range decided anew begins left of it).
    CHECK(r.region_um.left<n.raster.region_um.left && drawn.left_trim_mm==0.0);
    CheckRangeAnew(c,made.profile_bytes,"the range of the swapped edge rig whose left camera sees fewer rows");
    const auto again=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    CHECK(again.outcome.condition.has_value() && again.outcome.condition && again.outcome.condition->provisional_sha256==made.provisional_sha256);
}

// R6, a range that follows the revision and stays inside the sheet is the one that was made before: revision 1's range ends at 1150 mm,
// and with the bodies swapped (the right camera's cover 30 mm further right) the followed range ends at 1180 mm, inside the sheet's 1189 mm.
// Nothing is decided anew: the left edge and the rows are revision 1's.
void ProvisionalInsideTheSheetFollows(){
    std::cout<<"#470, the provisional condition where the followed range stays inside the sheet: followed as before\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(B,0,A,0);
    const auto s=MakeSettingsOfRig("inside-sheet-settings",EdgeRigText("3379.5","2455.5"),ps::Raster(975000,100000,1150000,260000,254),std::nullopt);
    const RecalibrationJobRequest defaults;
    const auto& n=s.loaded.condition.raster;
    const auto made=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    CHECK(made.condition.has_value() && !made.refusal.has_value());
    if(!made.condition){std::cerr<<"  refused: "<<made.detail<<"\n";return;}
    const auto& r=made.condition->loaded->condition.raster;
    std::cout<<"  raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)<<" bottom="<<MmOfUm(r.region_um.bottom)<<"\n";
    CHECK(r.dpi==n.dpi && r.region_um.left==n.region_um.left && r.region_um.top==n.region_um.top && r.region_um.bottom==n.region_um.bottom);
    CHECK(std::abs(MmOfUm(r.region_um.right)-1180.0)<0.5);
    CHECK(SameOutcome(made,m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash)));
}

// R6, a refusal because the cameras do not cover the range is not answered by a range decided anew: A's principal point is 300 pixels above
// B's, and revision 1's rows run from 460 to 480 mm. With the bodies swapped the left camera sees Y only to 455.6 mm, so none of those rows:
// the carried cameras are refused as uncovered, although a range could be decided anew from what they see (the premise below). The start
// from the drawing answers such a placement.
void ProvisionalUncoveredStays(){
    std::cout<<"#470, the carried cameras do not cover the range: refused as uncovered, not decided anew\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(B,0,A,0);
    const auto s=MakeSettingsOfRig("uncovered-settings",EdgeRigText("3679.5","2155.5"),ps::Raster(1010000,460000,1185000,480000,254),std::nullopt);
    const RecalibrationJobRequest defaults;
    CHECK(rc::RasterMayBeDecidedAnew(defaults.raster,defaults.seam));
    // The premise: a range can be decided anew from the carried cameras.
    const auto swapped=EdgeRigSwapped(s);
    const m2e::LayerTwoStrainDesignV3 layer_two{m2e::parallax_correction::kParallaxDesignDraft.weight_falloff_px,m2e::parallax_correction::kParallaxDesignDraft.maximum_strain};
    CHECK(rc::ProposeRasterAnewForCameras(s.loaded.condition,s.loaded.profile,s.profile,swapped[0],swapped[1],rc::kRasterAnewLeftMarginMm,layer_two).has_value());
    const auto made=m2e::MakeProvisionalCondition(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash);
    std::cout<<"  refusal_detail="<<(made.detail.empty()?"-":made.detail)<<"\n";
    CHECK(!made.condition.has_value() && made.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::uncovered) && made.detail!="profile-over-raster");
    CHECK(SameOutcome(made,m2e::MakeProvisionalConditionForView(s.loaded,s.profile,layout,defaults.raster,defaults.seam,kHash)));
}

// R6, the start from the drawing where revision 1's left edge would have to be pulled in past the seam: A's principal point is 1000 pixels
// right of B's. With the bodies swapped the left camera sees X from 540 to 1276 mm and the right one from 816 to 1552 mm. Revision 1's range
// begins at 445 mm with its seam column 900 at 535 mm: the left camera first sees column 951, and with the 5 mm margin 1001 columns would go.
// Before #470 that was the refusal "left-edge-past-seam" unless a camera was turned a quarter; now the start is made over the range decided anew.
void ProvisionalFromTheDrawingPastTheSeam(){
    std::cout<<"#470, the provisional condition from the drawing where the left edge would be pulled in past the seam (bodies swapped, nothing turned)\n";
    using rig_turn_cases_detail::A;
    using rig_turn_cases_detail::B;
    using rig_turn_cases_detail::Placed;
    const auto layout=Placed(B,0,A,0);
    const auto s=MakeSettingsOfRig("past-seam-settings",EdgeRigText("4679.5","2455.5"),ps::Raster(445000,100000,1185000,260000,254),std::nullopt);
    const RecalibrationJobRequest defaults;
    const auto& n=s.loaded.condition;
    CHECK(!rc::RasterIsDecidedAnew(layout,m2e::PlacementOfCondition(n),defaults.raster,defaults.seam));
    const auto swapped=EdgeRigSwapped(s);
    // The premise: the left camera sees every row, but only from beyond the seam's column.
    const auto seen=rc::RasterSeenFromTheLeftBy(n.raster,swapped[0],m2e::kProvisionalLeftMarginMm);
    CHECK(seen.has_value() && seen && seen->removed_columns>n.seam.column && seen->removed_columns<1010);
    const auto truth_right=StandingFurtherLeft(swapped[1],20.0);   // its cover: X from 796 to 1532 mm
    const auto left=DrawDocument(swapped[0]),right=DrawDocument(truth_right);
    const auto before=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,rc::RasterPlacement::follow_camera_b,
        rc::SeamPlacement::keep_previous,kHash);
    CHECK(before.wide_determined && !before.outcome.condition.has_value() &&
        before.outcome.refusal==std::optional<m2e::ProvisionalRefusal>(m2e::ProvisionalRefusal::uncovered) && before.outcome.detail=="left-edge-past-seam");
    const auto drawn=m2e::MakeProvisionalConditionFromDrawing(s.loaded,s.profile,layout,left,right,defaults.raster,defaults.seam,kHash);
    std::cout<<"  wide_determined="<<drawn.wide_determined<<" wide_reason="<<(drawn.wide_reason.empty()?"-":drawn.wide_reason)<<" left_trim_mm="<<drawn.left_trim_mm
             <<" refusal_detail="<<(drawn.outcome.detail.empty()?"-":drawn.outcome.detail)<<"\n";
    CHECK(drawn.wide_ran && drawn.wide_determined && drawn.outcome.condition.has_value() && !drawn.outcome.refusal.has_value());
    if(!drawn.outcome.condition)return;
    const auto& made=*drawn.outcome.condition;
    const auto& c=made.loaded->condition;
    const auto& r=c.raster;
    std::cout<<"  raster mm left="<<MmOfUm(r.region_um.left)<<" top="<<MmOfUm(r.region_um.top)<<" right="<<MmOfUm(r.region_um.right)<<" bottom="<<MmOfUm(r.region_um.bottom)
             <<" px="<<r.width_pixels<<"x"<<r.height_pixels<<" seam_column="<<c.seam.column<<"\n";
    CHECK(made.parent_sha256==s.loaded.file_sha256 && m2e::PlacementOfCondition(c)==layout && c.seam.origin==m2e::FixedSeamOrigin::band_center_provisional);
    CHECK(CameraGapMm(made.loaded->profile.parameters.camera_b.document_to_image,truth_right.document_to_image,kEdgeRigOverlapPoints)<1.0);
    // From 5 mm inside what the left camera sees (540 mm, seen 2.4 mm inside its sensor's side) to where the right camera's cover ends
    // (1532 mm), and the seam in the overlap of the two (796 to 1276 mm).
    CHECK(r.dpi==n.raster.dpi && std::abs(MmOfUm(r.region_um.left)-547.5)<2.0);
    CHECK(MmOfUm(r.region_um.right)>1532.0-kPoseRangeComesInMm-1.0 && MmOfUm(r.region_um.right)<=1533.1);
    const double seam_mm=MmOfUm(r.region_um.left)+c.seam.column*25.4/r.dpi;
    CHECK(seam_mm>796.0 && seam_mm<1276.0);
    // The left edge moved in from revision 1's by what the result says.
    CHECK(drawn.left_trim_mm>100.0 && std::abs(drawn.left_trim_mm-MmOfUm(r.region_um.left-n.raster.region_um.left))<1e-9);
    CheckRangeAnew(c,made.profile_bytes,"the range of the swapped edge rig whose left camera begins beyond the seam");
}

// A0_RIG_LAYOUT_ONLY: when set, only the sections whose name contains it run (for running one part of this long test by hand). A run in
// which it names no section fails.
std::string only_sections;
int sections_run=0;
void Guard(const char* name,const std::function<void()>& section){
    if(!only_sections.empty() && !Has(name,only_sections))return;
    ++sections_run;
    try{section();}
    catch(const std::exception& error){++checks;++failures;std::cerr<<"FAILED: "<<name<<" threw: "<<error.what()<<'\n';}
}
}

int main(int argc,char* argv[]){
    try{
        if(argc!=2)throw std::invalid_argument("expected the shared rig profile v2 fixture folder");
        ps::detail::Hr(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        fixture=ReadAll(fs::path(argv[1])/"calibrated-draft.json");
        if(fixture.empty())throw std::runtime_error("the fixture profile is missing");
        root=TempParent()/("a0-recal-rig-layout-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        {
            char* value=nullptr;size_t length=0;
            if(_dupenv_s(&value,&length,"A0_RIG_LAYOUT_ONLY")==0 && value!=nullptr){only_sections=value;std::free(value);}
        }
        fs::create_directories(root);
        // R1 first: the path of the mat after a quarter turn.
        Guard("R1 twelve-2",[]{MatPathAfterATurn("twelve-2",kTwelvePlacements[2]);});
        Guard("R1 twelve-3",[]{MatPathAfterATurn("twelve-3",kTwelvePlacements[3]);});
        Guard("R1 twelve-8",[]{MatPathAfterATurn("twelve-8",kTwelvePlacements[8]);});
        Guard("R1 blank mat",[]{BlankMatAfterATurn();});
        const auto settings=MakeSettings("settings");
        Guard("one pair",[&]{OnePairPath(settings);});
        Guard("mat path",[&]{MatPath(settings);});
        Guard("provisional times",[&]{ProvisionalTimes(settings);});
        Guard("errors",[&]{Errors(settings);});
        Guard("T-A7 formulas",[]{WideStartFormulas(MakeTurnRigSettings("wide-formulas"));});
        Guard("T-A7 wide start",[]{WideStartPerSide(MakeTurnRigSettings("wide-settings"));});
        Guard("H-3 windows",[]{CommonShapeWindowsPure();});
        Guard("H-3 wide start, shapes that differ",[]{WideStartMixedShapes(MakeTurnRigSettings("wide-mixed"));});
        {
            // #468: the carried cameras leave no provisional condition; the pair with the drawing makes it (both bodies turned a quarter, and one turned).
            using namespace rig_turn_cases_detail;
            Guard("#468 raster seen from the left",[]{RasterSeenFromTheLeft();});
            Guard("#468 provisional from the drawing, A1-B1",[]{ProvisionalFromTheDrawing("a1-b1",Placed(A,1,B,1),true);});
            Guard("#468 provisional from the drawing, A0-B1",[]{ProvisionalFromTheDrawing("a0-b1",Placed(A,0,B,1),false);});
            Guard("#468 whole path from the drawing",[]{DrawingStartWholePath();});
        }
        {
            // #470: the range decided anew when a camera is turned a quarter.
            using namespace rig_turn_cases_detail;
            Guard("#470 view as before",[]{ViewRangeAsBefore();});
            Guard("#470 view anew, A1-B1",[]{ViewRangeDecidedAnew("a1-b1",Placed(A,1,B,1),AnewEdges{382.0,925.6,608.0,-128.0,kPoseRangeComesInMm});});
            Guard("#470 view anew, A0-B1",[]{ViewRangeDecidedAnew("a0-b1",Placed(A,0,B,1),AnewEdges{259.6,925.6,485.6,-5.6,7.6});});
            Guard("#470 view anew, A2-B1",[]{ViewRangeDecidedAnew("a2-b1",Placed(A,2,B,1),AnewEdges{259.6,925.6,485.6,-5.6,7.6});});
            Guard("#470 view anew, A1-B0",[]{ViewRangeDecidedAnew("a1-b0",Placed(A,1,B,0),AnewEdges{382.0,1048.0,485.6,-5.6,kPoseRangeComesInMm});});
            Guard("#470 chain",[]{QuarterTurnChain();});
            Guard("#470 fallback",[]{MatPathFallsBack();});
            Guard("#470 provisional past the sheet",[]{ProvisionalPastTheSheet();});
            Guard("#470 provisional past the sheet, nothing anew",[]{ProvisionalPastTheSheetNothingAnew();});
            Guard("#470 provisional from the drawing, rows unseen",[]{ProvisionalFromTheDrawingRowsUnseen();});
            Guard("#470 provisional inside the sheet",[]{ProvisionalInsideTheSheetFollows();});
            Guard("#470 provisional uncovered stays",[]{ProvisionalUncoveredStays();});
            Guard("#470 provisional from the drawing, past the seam",[]{ProvisionalFromTheDrawingPastTheSeam();});
        }
        {
            using namespace rig_turn_cases_detail;
            // Two placements whose sides differ in shape, both bodies turned a quarter, and the bodies swapped with nothing turned.
            const std::array<std::pair<const char*,m2e::RigPlacement>,4> real{{{"a0-b1",Placed(A,0,B,1)},{"a1-b0",Placed(A,1,B,0)},{"a1-b1",Placed(A,1,B,1)},{"b0-a0",Placed(B,0,A,0)}}};
            for(const auto& item:real)Guard("H-3 real mat path",[&]{MatPathReal(item.first,item.second);});
            std::cout<<"H-3, the real path of the mat with tilted cameras (measured only)\n";
            for(const auto& item:real)Guard("H-3 real mat path, tilted",[&]{MatPathRealTiltedMeasured(item.first,item.second,&item==&real[3]);});
            Guard("H-3 real mat path, tilted, today",[]{MatPathRealTiltedToday("today",0,true);});
            Guard("H-3 real mat path, tilted, today with the tilt of a quarter",[]{MatPathRealTiltedToday("today-quarter",1,false);});
        }
        std::error_code ignored;fs::remove_all(root,ignored);
    }catch(const std::exception& e){++failures;std::cerr<<"unexpected exception: "<<e.what()<<'\n';}
    if(!only_sections.empty()){
        std::cout<<"A0_RIG_LAYOUT_ONLY is set: only "<<sections_run<<" sections ran, a part of this test\n";
        if(sections_run==0){++failures;std::cerr<<"FAILED: A0_RIG_LAYOUT_ONLY names no section\n";}
    }
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
